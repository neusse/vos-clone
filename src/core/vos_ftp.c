#include "core/vos_ftp.h"
#include "core/vos_fs.h"
#include "core/vos_log.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FTP_LINE_MAX    320
#define FTP_CHUNK_BYTES 2920
#define FTP_TMP_PATH    "/System/.ftp_upload.tmp"

struct vos_ftp_session {
    vos_ftp_transport_t tr;

    char line_buf[FTP_LINE_MAX];
    size_t line_len;

    bool authed;
    char pending_user[32];
    char cwd[VOS_FS_MAX_PATH];
    char rnfr_path[VOS_FS_MAX_PATH];

    bool pasv_ready;
    vos_ftp_data_op_t data_op;
    bool sent_150;
    bool data_started;

    /* Active transfer handles */
    vos_dir_t  *list_dir;
    bool        list_eof;
    uint32_t    list_entries;
    vos_file_t *xfer_file;
    char        stor_target[VOS_FS_MAX_PATH];
    bool        stor_error;
    uint8_t     retr_buf[FTP_CHUNK_BYTES];
    size_t      pending_off;
    size_t      pending_len;

    uint32_t transfers;
};

static void ctrl_reply(vos_ftp_session_t *s, const char *msg) {
    if (s && s->tr.ctrl_send && msg) {
        s->tr.ctrl_send(s->tr.ctx, msg, strlen(msg));
    }
}

static void resolve_ftp_path(const vos_ftp_session_t *s, const char *arg, char *out, size_t out_sz) {
    if (!arg || !arg[0]) {
        snprintf(out, out_sz, "%s", s->cwd);
        return;
    }
    char raw[VOS_FS_MAX_PATH * 2];
    if (arg[0] == '/') {
        snprintf(raw, sizeof(raw), "%s", arg);
    } else if (strcmp(s->cwd, "/") == 0) {
        snprintf(raw, sizeof(raw), "/%s", arg);
    } else {
        snprintf(raw, sizeof(raw), "%s/%s", s->cwd, arg);
    }
    if (vos_fs_normalize_path(raw, out, out_sz) != VOS_FS_OK) {
        snprintf(out, out_sz, "/");
    }
}

static void cleanup_data_handles(vos_ftp_session_t *s, bool abort_stor) {
    if (s->list_dir) {
        vos_fs_closedir(s->list_dir);
        s->list_dir = NULL;
    }
    if (s->xfer_file) {
        vos_fs_close(s->xfer_file);
        s->xfer_file = NULL;
        if (abort_stor && s->data_op == VOS_FTP_DATA_STOR) {
            (void)vos_fs_remove(FTP_TMP_PATH);
        }
    }
    s->data_op = VOS_FTP_DATA_NONE;
    s->sent_150 = false;
    s->data_started = false;
    s->pasv_ready = false;
    s->list_eof = false;
    s->list_entries = 0;
    s->pending_off = 0;
    s->pending_len = 0;
    s->stor_target[0] = '\0';
    s->stor_error = false;
}

static bool flush_pending_data(vos_ftp_session_t *s) {
    if (s->pending_off >= s->pending_len) {
        s->pending_off = 0;
        s->pending_len = 0;
        return true;
    }
    if (!s->tr.data_send || !s->tr.data_send_avail) return false;
    size_t rem = s->pending_len - s->pending_off;
    size_t avail = s->tr.data_send_avail(s->tr.ctx);
    if (avail == 0) return false;
    size_t chunk = rem < avail ? rem : avail;
    if (!s->tr.data_send(s->tr.ctx, s->retr_buf + s->pending_off, chunk)) {
        return false;
    }
    s->pending_off += chunk;
    if (s->pending_off >= s->pending_len) {
        s->pending_off = 0;
        s->pending_len = 0;
        return true;
    }
    return false;
}

static void begin_data_transfer_if_ready(vos_ftp_session_t *s) {
    if (s->data_op == VOS_FTP_DATA_NONE) return;
    if (!s->sent_150) {
        s->sent_150 = true;
        vos_log("FTP", "150 start op=%d conn=%d",
                (int)s->data_op,
                (s->tr.data_is_connected && s->tr.data_is_connected(s->tr.ctx)) ? 1 : 0);
        ctrl_reply(s, "150 Opening BINARY mode data connection.\r\n");
    }
    if (s->data_started) return;
    if (!s->tr.data_is_connected || !s->tr.data_is_connected(s->tr.ctx)) return;

    s->data_started = true;
    vos_ftp_session_poll(s);
}

static void pump_list(vos_ftp_session_t *s) {
    if (!s->list_dir || !s->tr.data_send || !s->tr.data_send_avail) return;

    for (int rounds = 0; rounds < 8; rounds++) {
        if (!flush_pending_data(s)) return;

        if (s->list_eof) {
            uint32_t count = s->list_entries;
            cleanup_data_handles(s, false);
            if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
            vos_log("FTP", "226 LIST done (%u entries)", (unsigned)count);
            ctrl_reply(s, "226 Directory send OK.\r\n");
            return;
        }

        /* Batch multiple directory rows into retr_buf (1 KB) to avoid tiny TCP segments */
        while (sizeof(s->retr_buf) - s->pending_len >= 256u) {
            vos_fs_dirent_t ent;
            bool has = false;
            if (vos_fs_readdir(s->list_dir, &ent, &has) != VOS_FS_OK || !has) {
                s->list_eof = true;
                break;
            }
            int n;
            if (s->data_op == VOS_FTP_DATA_NLST) {
                n = snprintf((char *)(s->retr_buf + s->pending_len),
                             sizeof(s->retr_buf) - s->pending_len,
                             "%s\r\n", ent.name);
            } else {
                /* Standard Unix ls -l format understood by FileZilla, WinSCP, Windows Explorer */
                n = snprintf((char *)(s->retr_buf + s->pending_len),
                             sizeof(s->retr_buf) - s->pending_len,
                             "%s 1 vos vos %10u Jan 01 00:00 %s\r\n",
                             ent.is_dir ? "drwxr-xr-x" : "-rw-r--r--",
                             ent.is_dir ? 0u : (unsigned)ent.size,
                             ent.name);
            }
            if (n > 0) {
                size_t cap = sizeof(s->retr_buf) - s->pending_len;
                s->pending_len += ((size_t)n < cap) ? (size_t)n : (cap - 1u);
                s->list_entries++;
            }
        }

        if (s->pending_len > 0) {
            if (!flush_pending_data(s)) return;
        }
        if (s->list_eof && s->pending_len == 0) {
            uint32_t count = s->list_entries;
            cleanup_data_handles(s, false);
            if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
            vos_log("FTP", "226 LIST done (%u entries)", (unsigned)count);
            ctrl_reply(s, "226 Directory send OK.\r\n");
            return;
        }
    }
}

static void pump_retr(vos_ftp_session_t *s) {
    if (!s->xfer_file || !s->tr.data_send || !s->tr.data_send_avail) return;

    /* Send up to 4 chunks per poll tick so UI & input stay smooth during large files */
    for (int chunks = 0; chunks < 4; chunks++) {
        if (!flush_pending_data(s)) return;

        size_t avail = s->tr.data_send_avail(s->tr.ctx);
        if (avail < 256u) return;
        size_t want = avail < sizeof(s->retr_buf) ? avail : sizeof(s->retr_buf);
        size_t got = 0;
        vos_fs_err_t err = vos_fs_read(s->xfer_file, s->retr_buf, want, &got);
        if (err != VOS_FS_OK) {
            cleanup_data_handles(s, false);
            if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
            vos_log("FTP", "451 RETR read err=%d", (int)err);
            ctrl_reply(s, "451 Read error.\r\n");
            return;
        }
        if (got == 0) {
            cleanup_data_handles(s, false);
            if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
            s->transfers++;
            vos_log("FTP", "226 RETR complete");
            ctrl_reply(s, "226 Transfer complete.\r\n");
            return;
        }
        s->pending_off = 0;
        s->pending_len = got;
        if (!flush_pending_data(s)) return;
    }
}

static void handle_command(vos_ftp_session_t *s, char *line) {
    /* Strip trailing CR/LF */
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
        line[--len] = '\0';
    }
    if (len == 0) return;

    /* Split verb and argument */
    char verb[16];
    size_t vlen = 0;
    const char *p = line;
    while (*p && !isspace((unsigned char)*p) && vlen + 1 < sizeof(verb)) {
        verb[vlen++] = (char)toupper((unsigned char)*p++);
    }
    verb[vlen] = '\0';
    while (*p == ' ' || *p == '\t') p++;
    const char *arg = p;

    if (strcmp(verb, "PASS") == 0) {
        vos_log("FTP", "CMD PASS ***");
    } else {
        vos_log("FTP", "CMD %s %.40s", verb, arg);
    }

    /* Commands allowed before authentication */
    if (strcmp(verb, "USER") == 0) {
        snprintf(s->pending_user, sizeof(s->pending_user), "%s", arg);
        s->authed = false;
        ctrl_reply(s, "331 Password required.\r\n");
        return;
    }
    if (strcmp(verb, "PASS") == 0) {
        bool is_anon = (strcmp(s->pending_user, "anonymous") == 0 ||
                        strcmp(s->pending_user, "ANONYMOUS") == 0 ||
                        strcmp(s->pending_user, "ftp") == 0);
        if (is_anon || (strcmp(s->pending_user, VOS_FTP_DEFAULT_USER) == 0 &&
                        strcmp(arg, VOS_FTP_DEFAULT_PASS) == 0)) {
            s->authed = true;
            ctrl_reply(s, "230 Logged in to V OS PicoCalc.\r\n");
        } else {
            s->authed = false;
            ctrl_reply(s, "530 Login incorrect (use picocalc/picocalc or anonymous).\r\n");
        }
        return;
    }
    if (strcmp(verb, "QUIT") == 0) {
        ctrl_reply(s, "221 Goodbye.\r\n");
        cleanup_data_handles(s, true);
        if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
        if (s->tr.ctrl_close) s->tr.ctrl_close(s->tr.ctx);
        return;
    }
    if (strcmp(verb, "SYST") == 0) {
        ctrl_reply(s, "215 UNIX Type: L8\r\n");
        return;
    }
    if (strcmp(verb, "FEAT") == 0) {
        ctrl_reply(s, "211-Features:\r\n PASV\r\n SIZE\r\n UTF8\r\n211 End\r\n");
        return;
    }
    if (strcmp(verb, "OPTS") == 0 || strcmp(verb, "NOOP") == 0) {
        ctrl_reply(s, "200 OK.\r\n");
        return;
    }

    if (!s->authed) {
        ctrl_reply(s, "530 Please login with USER and PASS.\r\n");
        return;
    }

    if (strcmp(verb, "TYPE") == 0) {
        ctrl_reply(s, "200 Type set.\r\n");
        return;
    }
    if (strcmp(verb, "PWD") == 0 || strcmp(verb, "XPWD") == 0) {
        char resp[VOS_FS_MAX_PATH + 32];
        snprintf(resp, sizeof(resp), "257 \"%s\" is current directory.\r\n", s->cwd);
        ctrl_reply(s, resp);
        return;
    }
    if (strcmp(verb, "CWD") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        vos_fs_stat_t st;
        if (vos_fs_stat(target, &st) == VOS_FS_OK && st.is_dir) {
            snprintf(s->cwd, sizeof(s->cwd), "%s", target);
            ctrl_reply(s, "250 Directory changed.\r\n");
        } else {
            ctrl_reply(s, "550 Directory not found.\r\n");
        }
        return;
    }
    if (strcmp(verb, "CDUP") == 0) {
        if (strcmp(s->cwd, "/") != 0) {
            char *sl = strrchr(s->cwd, '/');
            if (!sl || sl == s->cwd) snprintf(s->cwd, sizeof(s->cwd), "/");
            else *sl = '\0';
        }
        ctrl_reply(s, "250 Directory changed.\r\n");
        return;
    }
    if (strcmp(verb, "PASV") == 0) {
        cleanup_data_handles(s, true);
        if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
        uint8_t ip[4] = {0, 0, 0, 0};
        uint16_t port = 0;
        if (s->tr.data_listen && s->tr.data_listen(s->tr.ctx, ip, &port)) {
            s->pasv_ready = true;
            char resp[96];
            snprintf(resp, sizeof(resp),
                     "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u).\r\n",
                     ip[0], ip[1], ip[2], ip[3],
                     (unsigned)((port >> 8) & 0xFFu), (unsigned)(port & 0xFFu));
            vos_log("FTP", "227 PASV %u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], (unsigned)port);
            ctrl_reply(s, resp);
        } else {
            vos_log("FTP", "425 PASV listen failed");
            ctrl_reply(s, "425 Cannot open passive connection.\r\n");
        }
        return;
    }
    if (strcmp(verb, "SIZE") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        vos_fs_stat_t st;
        if (vos_fs_stat(target, &st) == VOS_FS_OK && !st.is_dir) {
            char resp[48];
            snprintf(resp, sizeof(resp), "213 %u\r\n", (unsigned)st.size);
            ctrl_reply(s, resp);
        } else {
            ctrl_reply(s, "550 File not found.\r\n");
        }
        return;
    }
    if (strcmp(verb, "LIST") == 0 || strcmp(verb, "NLST") == 0) {
        if (!s->pasv_ready) {
            ctrl_reply(s, "425 Use PASV first.\r\n");
            return;
        }
        /* Ignore flags like "-la" sent by some clients */
        const char *path_arg = arg;
        while (*path_arg == '-') {
            while (*path_arg && !isspace((unsigned char)*path_arg)) path_arg++;
            while (*path_arg == ' ' || *path_arg == '\t') path_arg++;
        }
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, path_arg, target, sizeof(target));
        vos_dir_t *d = NULL;
        if (vos_fs_opendir(target, &d) != VOS_FS_OK) {
            ctrl_reply(s, "550 Cannot open directory.\r\n");
            return;
        }
        s->list_dir = d;
        s->list_eof = false;
        s->list_entries = 0;
        s->pending_off = 0;
        s->pending_len = 0;
        s->data_op = (strcmp(verb, "NLST") == 0) ? VOS_FTP_DATA_NLST : VOS_FTP_DATA_LIST;
        s->sent_150 = false;
        s->data_started = false;
        begin_data_transfer_if_ready(s);
        return;
    }
    if (strcmp(verb, "RETR") == 0) {
        if (!s->pasv_ready) {
            ctrl_reply(s, "425 Use PASV first.\r\n");
            return;
        }
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        vos_file_t *f = NULL;
        if (vos_fs_open(target, VOS_FS_READ, &f) != VOS_FS_OK) {
            ctrl_reply(s, "550 File not found.\r\n");
            return;
        }
        s->xfer_file = f;
        s->pending_off = 0;
        s->pending_len = 0;
        s->data_op = VOS_FTP_DATA_RETR;
        s->sent_150 = false;
        s->data_started = false;
        begin_data_transfer_if_ready(s);
        return;
    }
    if (strcmp(verb, "STOR") == 0) {
        if (!s->pasv_ready) {
            ctrl_reply(s, "425 Use PASV first.\r\n");
            return;
        }
        if (!arg[0]) {
            ctrl_reply(s, "501 Missing filename.\r\n");
            return;
        }
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        (void)vos_fs_mkdir("/System");
        vos_file_t *f = NULL;
        if (vos_fs_open(FTP_TMP_PATH, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) != VOS_FS_OK) {
            ctrl_reply(s, "550 Cannot create upload temp file.\r\n");
            return;
        }
        s->xfer_file = f;
        snprintf(s->stor_target, sizeof(s->stor_target), "%s", target);
        s->stor_error = false;
        s->pending_off = 0;
        s->pending_len = 0;
        s->data_op = VOS_FTP_DATA_STOR;
        s->sent_150 = false;
        s->data_started = false;
        begin_data_transfer_if_ready(s);
        return;
    }
    if (strcmp(verb, "DELE") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        if (vos_fs_remove(target) == VOS_FS_OK) ctrl_reply(s, "250 File deleted.\r\n");
        else ctrl_reply(s, "550 Delete failed.\r\n");
        return;
    }
    if (strcmp(verb, "MKD") == 0 || strcmp(verb, "XMKD") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        if (vos_fs_mkdir(target) == VOS_FS_OK) ctrl_reply(s, "257 Directory created.\r\n");
        else ctrl_reply(s, "550 Create directory failed.\r\n");
        return;
    }
    if (strcmp(verb, "RMD") == 0 || strcmp(verb, "XRMD") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        if (vos_fs_remove(target) == VOS_FS_OK) ctrl_reply(s, "250 Directory removed.\r\n");
        else ctrl_reply(s, "550 Remove directory failed.\r\n");
        return;
    }
    if (strcmp(verb, "RNFR") == 0) {
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        vos_fs_stat_t st;
        if (vos_fs_stat(target, &st) == VOS_FS_OK) {
            snprintf(s->rnfr_path, sizeof(s->rnfr_path), "%s", target);
            ctrl_reply(s, "350 Ready for RNTO.\r\n");
        } else {
            s->rnfr_path[0] = '\0';
            ctrl_reply(s, "550 File not found.\r\n");
        }
        return;
    }
    if (strcmp(verb, "RNTO") == 0) {
        if (!s->rnfr_path[0]) {
            ctrl_reply(s, "503 Send RNFR first.\r\n");
            return;
        }
        char target[VOS_FS_MAX_PATH];
        resolve_ftp_path(s, arg, target, sizeof(target));
        vos_fs_err_t err = vos_fs_rename(s->rnfr_path, target);
        s->rnfr_path[0] = '\0';
        if (err == VOS_FS_OK) ctrl_reply(s, "250 Renamed.\r\n");
        else ctrl_reply(s, "550 Rename failed.\r\n");
        return;
    }

    ctrl_reply(s, "502 Command not implemented.\r\n");
}

vos_ftp_session_t *vos_ftp_session_create(const vos_ftp_transport_t *tr) {
    if (!tr) return NULL;
    vos_ftp_session_t *s = (vos_ftp_session_t *)calloc(1, sizeof(vos_ftp_session_t));
    if (!s) return NULL;
    s->tr = *tr;
    snprintf(s->cwd, sizeof(s->cwd), "/");
    ctrl_reply(s, "220 V OS PicoCalc FTP Server Ready.\r\n");
    return s;
}

void vos_ftp_session_destroy(vos_ftp_session_t *s) {
    if (!s) return;
    cleanup_data_handles(s, true);
    free(s);
}

void vos_ftp_session_on_ctrl_rx(vos_ftp_session_t *s, const uint8_t *data, size_t len) {
    if (!s || !data) return;
    for (size_t i = 0; i < len; i++) {
        char c = (char)data[i];
        if (c == '\n') {
            s->line_buf[s->line_len] = '\0';
            handle_command(s, s->line_buf);
            s->line_len = 0;
        } else if (c != '\r') {
            if (s->line_len + 1 < sizeof(s->line_buf)) {
                s->line_buf[s->line_len++] = c;
            }
        }
    }
}

void vos_ftp_session_on_data_connected(vos_ftp_session_t *s) {
    if (!s) return;
    begin_data_transfer_if_ready(s);
}

void vos_ftp_session_on_data_rx(vos_ftp_session_t *s, const uint8_t *data, size_t len) {
    if (!s || !data || len == 0) return;
    if (s->data_op != VOS_FTP_DATA_STOR || !s->xfer_file || s->stor_error) return;
    size_t written = 0;
    if (vos_fs_write(s->xfer_file, data, len, &written) != VOS_FS_OK || written != len) {
        s->stor_error = true;
    }
}

void vos_ftp_session_on_data_eof(vos_ftp_session_t *s) {
    if (!s || s->data_op == VOS_FTP_DATA_NONE) return;

    if (s->data_op != VOS_FTP_DATA_STOR) {
        /* Peer closed data channel unexpectedly during LIST/RETR */
        cleanup_data_handles(s, false);
        if (s->tr.data_close) s->tr.data_close(s->tr.ctx);
        vos_log("FTP", "426 data channel closed early");
        ctrl_reply(s, "426 Connection closed; transfer aborted.\r\n");
        return;
    }

    bool err = s->stor_error;
    char target[VOS_FS_MAX_PATH];
    snprintf(target, sizeof(target), "%s", s->stor_target);

    if (s->xfer_file) {
        if (vos_fs_close(s->xfer_file) != VOS_FS_OK) err = true;
        s->xfer_file = NULL;
    }
    if (s->tr.data_close) s->tr.data_close(s->tr.ctx);

    s->data_op = VOS_FTP_DATA_NONE;
    s->sent_150 = false;
    s->data_started = false;
    s->pasv_ready = false;
    s->pending_off = 0;
    s->pending_len = 0;
    s->stor_target[0] = '\0';
    s->stor_error = false;

    if (err || !target[0]) {
        (void)vos_fs_remove(FTP_TMP_PATH);
        ctrl_reply(s, "451 Upload failed; original file preserved.\r\n");
        return;
    }

    /* Atomic swap: preserve original file until upload fully succeeded */
    (void)vos_fs_remove(target);
    if (vos_fs_rename(FTP_TMP_PATH, target) == VOS_FS_OK) {
        s->transfers++;
        ctrl_reply(s, "226 Upload complete.\r\n");
    } else {
        (void)vos_fs_remove(FTP_TMP_PATH);
        ctrl_reply(s, "550 Could not save uploaded file.\r\n");
    }
}

void vos_ftp_session_poll(vos_ftp_session_t *s) {
    if (!s || !s->data_started) return;
    if (s->data_op == VOS_FTP_DATA_LIST || s->data_op == VOS_FTP_DATA_NLST) {
        pump_list(s);
    } else if (s->data_op == VOS_FTP_DATA_RETR) {
        pump_retr(s);
    }
}

bool vos_ftp_session_is_busy(const vos_ftp_session_t *s) {
    return s && s->data_started && s->data_op != VOS_FTP_DATA_NONE;
}

uint32_t vos_ftp_session_transfers(const vos_ftp_session_t *s) {
    return s ? s->transfers : 0u;
}
