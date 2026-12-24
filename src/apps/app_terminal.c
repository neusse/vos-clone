#include "apps/apps.h"
#include "cc/vos_cc.h"
#include "core/vos_fs.h"
#include "core/vos_ftp.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "gui/gfx.h"
#include "gui/modal.h"
#include "python/vos_py.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TERM_MAX_LINES  80
#define TERM_LINE_COLS  42
#define TERM_INPUT_MAX  160
#define TERM_MULTI_MAX  1024
#define TERM_HIST_MAX   12

typedef struct {
    char lines[TERM_MAX_LINES][TERM_LINE_COLS + 1];
    int  line_count;
    int  cur_col;
    int  scroll_back; /* 0 = pinned at bottom */

    char input[TERM_INPUT_MAX];
    size_t input_len;

    char multi[TERM_MULTI_MAX];
    size_t multi_len;
    bool in_multi;

    char history[TERM_HIST_MAX][TERM_INPUT_MAX];
    int  hist_count;
    int  hist_pos;

    bool python_mode;
    char cwd[VOS_FS_MAX_PATH];
    bool inited;
} term_state_t;

static term_state_t s_term;

static void term_push_newline(void) {
    if (s_term.line_count >= TERM_MAX_LINES) {
        memmove(s_term.lines[0], s_term.lines[1],
                (size_t)(TERM_MAX_LINES - 1) * sizeof(s_term.lines[0]));
        s_term.line_count = TERM_MAX_LINES - 1;
    }
    s_term.lines[s_term.line_count][0] = '\0';
    s_term.line_count++;
    s_term.cur_col = 0;
}

static void term_write(const char *data, size_t len) {
    if (s_term.line_count == 0) {
        term_push_newline();
    }
    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r') continue;
        if (c == '\n') {
            term_push_newline();
            continue;
        }
        if (c == '\t') {
            for (int k = 0; k < 2; k++) {
                if (s_term.cur_col >= TERM_LINE_COLS) term_push_newline();
                char *row = s_term.lines[s_term.line_count - 1];
                row[s_term.cur_col++] = ' ';
                row[s_term.cur_col] = '\0';
            }
            continue;
        }
        if (c < 32 || c > 126) c = '?';
        if (s_term.cur_col >= TERM_LINE_COLS) {
            term_push_newline();
        }
        char *row = s_term.lines[s_term.line_count - 1];
        row[s_term.cur_col++] = c;
        row[s_term.cur_col] = '\0';
    }
    s_term.scroll_back = 0;
}

static void term_puts(const char *s) {
    if (s) term_write(s, strlen(s));
}

static void term_py_out_cb(const char *data, size_t len, void *ctx) {
    (void)ctx;
    term_write(data, len);
}

static void term_clear(void) {
    s_term.line_count = 0;
    s_term.cur_col = 0;
    s_term.scroll_back = 0;
    term_push_newline();
}

static void term_py_clear_cb(void *ctx) {
    (void)ctx;
    term_clear();
}

static void term_ensure_init(void) {
    if (s_term.inited) return;
    memset(&s_term, 0, sizeof(s_term));
    snprintf(s_term.cwd, sizeof(s_term.cwd), "/Python");
    s_term.python_mode = true; /* Open directly into MicroPython REPL! */
    s_term.hist_pos = -1;
    s_term.inited = true;

    vos_py_set_output(term_py_out_cb, NULL);
    vos_py_set_clear_cb(term_py_clear_cb, NULL);

    term_clear();
    term_puts("V OS Terminal + MicroPython 1.24\n");
    if (vos_py_is_ready()) {
        size_t tot = 0, fr = 0;
        vos_py_mem_info(&tot, &fr);
        char msg[64];
        snprintf(msg, sizeof(msg), "Py heap: %u KB free | import vos\n", (unsigned)(fr / 1024u));
        term_puts(msg);
        term_puts("Type 'shell' for CLI or 'help()'\n");
    } else {
        term_puts("MicroPython init failed!\n");
        s_term.python_mode = false;
    }
}

static void term_add_history(const char *line) {
    if (!line || !line[0]) return;
    if (s_term.hist_count > 0 && strcmp(s_term.history[s_term.hist_count - 1], line) == 0) {
        s_term.hist_pos = -1;
        return;
    }
    if (s_term.hist_count >= TERM_HIST_MAX) {
        memmove(s_term.history[0], s_term.history[1],
                (size_t)(TERM_HIST_MAX - 1) * sizeof(s_term.history[0]));
        s_term.hist_count = TERM_HIST_MAX - 1;
    }
    snprintf(s_term.history[s_term.hist_count++], TERM_INPUT_MAX, "%s", line);
    s_term.hist_pos = -1;
}

static void term_resolve_path(const char *arg, char *out, size_t out_sz) {
    if (!arg || !arg[0]) {
        snprintf(out, out_sz, "%s", s_term.cwd);
        return;
    }
    char raw[VOS_FS_MAX_PATH * 2];
    if (arg[0] == '/') {
        snprintf(raw, sizeof(raw), "%s", arg);
    } else if (strcmp(s_term.cwd, "/") == 0) {
        snprintf(raw, sizeof(raw), "/%s", arg);
    } else {
        snprintf(raw, sizeof(raw), "%s/%s", s_term.cwd, arg);
    }
    if (vos_fs_normalize_path(raw, out, out_sz) != VOS_FS_OK) {
        snprintf(out, out_sz, "%s", arg);
    }
}

static void term_cc_out_cb(const char *s, void *ctx) {
    (void)ctx;
    term_puts(s);
}

static void term_run_c_args(const char *path, int argc, char **argv) {
    term_ensure_init();
    if (!path || !path[0]) return;
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "\n# cc %.60s\n", path);
    term_puts(hdr);
    bool ok = false;
    int rc = vos_cc_run_file(path, argc, argv, term_cc_out_cb, NULL, &ok);
    if (ok) {
        char done[48];
        snprintf(done, sizeof(done), "\nCC = %d\n", rc);
        term_puts(done);
    }
    wm_mark_dirty();
}

void app_terminal_run_c(const char *path) {
    term_run_c_args(path, 0, NULL);
}

static void term_create_c_demos(void) {
    if (!vos_fs_is_mounted()) {
        term_puts("No SD card mounted.\n");
        return;
    }
    (void)vos_fs_mkdir("/C");
    const char *hello_c =
        "#include <stdio.h>\n"
        "#include <math.h>\n"
        "#include <vos.h>\n"
        "\n"
        "int main() {\n"
        "    int i;\n"
        "    printf(\"Hello from Native C on V OS!\\n\");\n"
        "    printf(\"Battery: %d%% | Wi-Fi: %s\\n\",\n"
        "           vos_battery(), vos_wifi_ok() ? \"ON\" : \"OFF\");\n"
        "    for (i = 1; i <= 5; i++) {\n"
        "        float r = sqrtf((float)i);\n"
        "        printf(\"  sqrt(%d) = %.3f\\n\", i, r);\n"
        "    }\n"
        "    vos_beep(1046, 40);\n"
        "    return 0;\n"
        "}\n";

    const char *ui_c =
        "#include <stdio.h>\n"
        "#include <vos.h>\n"
        "\n"
        "int main() {\n"
        "    int x = 60, y = 40, vx = 3, vy = 2;\n"
        "    int count = 0;\n"
        "    char buf[32];\n"
        "    vos_ui_open(\"C UI Demo\", 220, 168);\n"
        "    while (vos_ui_running()) {\n"
        "        int w = vos_win_w();\n"
        "        int h = vos_win_h();\n"
        "        vos_clear(vos_rgb(16, 28, 44));\n"
        "        vos_panel(6, 6, w - 12, h - 42, 1);\n"
        "        x = x + vx; y = y + vy;\n"
        "        if (x < 16 || x > w - 16) { vx = -vx; vos_beep(660, 10); }\n"
        "        if (y < 16 || y > h - 46) { vy = -vy; vos_beep(520, 10); }\n"
        "        vos_fill_circle(x, y, 8, VOS_CYAN);\n"
        "        vos_circle(x, y, 8, VOS_WHITE);\n"
        "        sprintf(buf, \"Clicks: %d\", count);\n"
        "        vos_text(12, 12, buf, VOS_YELLOW);\n"
        "        if (vos_button(6, h - 30, 62, 24, \"+1\")) {\n"
        "            count++;\n"
        "            vos_beep(880, 18);\n"
        "        }\n"
        "        if (vos_button(74, h - 30, 62, 24, \"Beep\")) {\n"
        "            vos_beep(1320, 35);\n"
        "        }\n"
        "        if (vos_button(142, h - 30, 62, 24, \"Reset\")) {\n"
        "            count = 0;\n"
        "            vos_beep(440, 20);\n"
        "        }\n"
        "        vos_ui_present();\n"
        "        vos_sleep(16);\n"
        "    }\n"
        "    vos_ui_close();\n"
        "    return count;\n"
        "}\n";

    vos_file_t *f = NULL;
    size_t w = 0;
    if (vos_fs_open("/C/hello.c", VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) == VOS_FS_OK) {
        vos_fs_write(f, hello_c, strlen(hello_c), &w);
        vos_fs_close(f);
        term_puts("Wrote /C/hello.c\n");
    }
    if (vos_fs_open("/C/ui_demo.c", VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) == VOS_FS_OK) {
        vos_fs_write(f, ui_c, strlen(ui_c), &w);
        vos_fs_close(f);
        term_puts("Wrote /C/ui_demo.c\n");
    }
    term_puts("Run: cc hello.c  or  cc ui_demo.c\n");
}

void app_terminal_run_py(const char *path) {
    term_ensure_init();
    if (!path || !path[0]) return;
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "\n# run %.60s\n", path);
    term_puts(hdr);
    vos_py_set_output(term_py_out_cb, NULL);
    vos_py_set_clear_cb(term_py_clear_cb, NULL);
    (void)vos_py_run_file(path);
    wm_mark_dirty();
}

static void term_create_demo_script(void) {
    if (!vos_fs_is_mounted()) {
        term_puts("No SD card mounted.\n");
        return;
    }
    (void)vos_fs_mkdir("/Python");
    const char *demo =
        "import math, vos\n"
        "print('Hello from MicroPython on V OS!')\n"
        "print('Battery:', vos.battery())\n"
        "print('Time   :', vos.time())\n"
        "print('Wi-Fi  :', vos.wifi())\n"
        "for i in range(1, 6):\n"
        "    print(i, 'sq =', i*i, 'sqrt =', round(math.sqrt(i), 3))\n"
        "vos.beep(880, 40)\n";
    vos_file_t *f = NULL;
    if (vos_fs_open("/Python/hello.py", VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) == VOS_FS_OK) {
        size_t w = 0;
        vos_fs_write(f, demo, strlen(demo), &w);
        vos_fs_close(f);
        term_puts("Wrote /Python/hello.py\n");
    } else {
        term_puts("Failed writing /Python/hello.py\n");
    }
}

static void term_exec_shell(const char *line) {
    /* Echo command */
    term_puts(s_term.cwd);
    term_puts("> ");
    term_puts(line);
    term_puts("\n");

    /* Skip leading whitespace */
    while (*line && isspace((unsigned char)*line)) line++;
    if (!*line) return;

    char cmd[32] = "";
    char arg[128] = "";
    const char *sp = line;
    size_t clen = 0;
    while (*sp && !isspace((unsigned char)*sp) && clen + 1 < sizeof(cmd)) {
        cmd[clen++] = *sp++;
    }
    cmd[clen] = '\0';
    while (*sp && isspace((unsigned char)*sp)) sp++;
    snprintf(arg, sizeof(arg), "%s", sp);
    /* Trim trailing whitespace from arg */
    size_t alen = strlen(arg);
    while (alen > 0 && isspace((unsigned char)arg[alen - 1])) arg[--alen] = '\0';

    if (strcmp(cmd, "help") == 0) {
        term_puts("Commands: cc ccdemo python run ls cd\n");
        term_puts("  pwd cat edit mkdir rm demo date\n");
        term_puts("  wifi ntp shot ftp log free open cls\n");
    } else if (strcmp(cmd, "cc") == 0) {
        if (!arg[0]) {
            term_puts("Usage: cc <file.c> [args...] | ccdemo\n");
            term_puts("Backend: ");
            term_puts(vos_cc_backend_name());
            term_puts("\n");
        } else {
            char arg_copy[128];
            snprintf(arg_copy, sizeof(arg_copy), "%s", arg);
            char *argv_cc[10];
            int argc_cc = 0;
            char *tok = arg_copy;
            while (*tok && argc_cc < 9) {
                while (*tok && isspace((unsigned char)*tok)) tok++;
                if (!*tok) break;
                argv_cc[argc_cc++] = tok;
                while (*tok && !isspace((unsigned char)*tok)) tok++;
                if (*tok) *tok++ = '\0';
            }
            argv_cc[argc_cc] = NULL;
            if (argc_cc > 0) {
                char p[VOS_FS_MAX_PATH];
                term_resolve_path(argv_cc[0], p, sizeof(p));
                vos_fs_stat_t st;
                if (vos_fs_stat(p, &st) != VOS_FS_OK && argv_cc[0][0] != '/') {
                    snprintf(p, sizeof(p), "/C/%.120s", argv_cc[0]);
                    if (vos_fs_stat(p, &st) != VOS_FS_OK && strrchr(argv_cc[0], '.') == NULL) {
                        snprintf(p, sizeof(p), "/C/%.116s.c", argv_cc[0]);
                    }
                }
                argv_cc[0] = p;
                term_run_c_args(p, argc_cc, argv_cc);
            }
        }
    } else if (strcmp(cmd, "ccdemo") == 0) {
        term_create_c_demos();
    } else if (strcmp(cmd, "python") == 0 || strcmp(cmd, "py") == 0) {
        if (arg[0]) {
            char p[VOS_FS_MAX_PATH];
            term_resolve_path(arg, p, sizeof(p));
            app_terminal_run_py(p);
        } else {
            s_term.python_mode = true;
            s_term.in_multi = false;
            s_term.multi_len = 0;
            term_puts("MicroPython REPL ('shell' to exit)\n");
        }
    } else if (strcmp(cmd, "run") == 0) {
        if (!arg[0]) {
            term_puts("Usage: run <file.py>\n");
        } else {
            char p[VOS_FS_MAX_PATH];
            term_resolve_path(arg, p, sizeof(p));
            vos_fs_stat_t st;
            if (vos_fs_stat(p, &st) != VOS_FS_OK && arg[0] != '/') {
                snprintf(p, sizeof(p), "/Python/%.120s", arg);
            }
            app_terminal_run_py(p);
        }
    } else if (strcmp(cmd, "clear") == 0 || strcmp(cmd, "cls") == 0) {
        term_clear();
    } else if (strcmp(cmd, "pwd") == 0) {
        term_puts(s_term.cwd);
        term_puts("\n");
    } else if (strcmp(cmd, "cd") == 0) {
        char p[VOS_FS_MAX_PATH];
        term_resolve_path(arg[0] ? arg : "/", p, sizeof(p));
        vos_fs_stat_t st;
        if (vos_fs_stat(p, &st) == VOS_FS_OK && st.is_dir) {
            snprintf(s_term.cwd, sizeof(s_term.cwd), "%s", p);
        } else {
            term_puts("Directory not found.\n");
        }
    } else if (strcmp(cmd, "ls") == 0) {
        char p[VOS_FS_MAX_PATH];
        term_resolve_path(arg, p, sizeof(p));
        vos_dir_t *d = NULL;
        if (vos_fs_opendir(p, &d) != VOS_FS_OK) {
            term_puts("Cannot list directory.\n");
        } else {
            vos_fs_dirent_t ent;
            bool has = false;
            int cnt = 0;
            while (vos_fs_readdir(d, &ent, &has) == VOS_FS_OK && has) {
                char row[64];
                if (ent.is_dir) {
                    snprintf(row, sizeof(row), "[D] %.54s\n", ent.name);
                } else {
                    snprintf(row, sizeof(row), "    %-22.22s %uB\n", ent.name, (unsigned)ent.size);
                }
                term_puts(row);
                cnt++;
            }
            vos_fs_closedir(d);
            if (cnt == 0) term_puts("(empty)\n");
        }
    } else if (strcmp(cmd, "cat") == 0) {
        if (!arg[0]) {
            term_puts("Usage: cat <file>\n");
        } else {
            char p[VOS_FS_MAX_PATH];
            term_resolve_path(arg, p, sizeof(p));
            vos_file_t *f = NULL;
            if (vos_fs_open(p, VOS_FS_READ, &f) != VOS_FS_OK) {
                term_puts("Cannot open file.\n");
            } else {
                char buf[256];
                size_t n = 0;
                size_t total = 0;
                while (total < 4096u && vos_fs_read(f, buf, sizeof(buf), &n) == VOS_FS_OK && n > 0) {
                    term_write(buf, n);
                    total += n;
                }
                vos_fs_close(f);
                term_puts("\n");
            }
        }
    } else if (strcmp(cmd, "edit") == 0) {
        if (!arg[0]) {
            term_puts("Usage: edit <file>\n");
        } else {
            char p[VOS_FS_MAX_PATH];
            term_resolve_path(arg, p, sizeof(p));
            app_notepad_open_file(p);
            wm_open_app("notepad");
        }
    } else if (strcmp(cmd, "mkdir") == 0) {
        char p[VOS_FS_MAX_PATH];
        term_resolve_path(arg, p, sizeof(p));
        if (vos_fs_mkdir(p) == VOS_FS_OK) term_puts("OK\n");
        else term_puts("mkdir failed.\n");
    } else if (strcmp(cmd, "rm") == 0) {
        char p[VOS_FS_MAX_PATH];
        term_resolve_path(arg, p, sizeof(p));
        if (vos_fs_remove(p) == VOS_FS_OK) term_puts("Removed.\n");
        else term_puts("rm failed.\n");
    } else if (strcmp(cmd, "demo") == 0) {
        term_create_demo_script();
    } else if (strcmp(cmd, "date") == 0) {
        vos_datetime_t dt;
        if (vos_time_get_local(&dt)) {
            char out[48];
            snprintf(out, sizeof(out), "%04d-%02d-%02d %02d:%02d:%02d (UTC%+d)\n",
                     dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec, (int)vos_net_get_tz_offset());
            term_puts(out);
        } else {
            term_puts("RTC not synced (run 'ntp').\n");
        }
    } else if (strcmp(cmd, "wifi") == 0) {
        term_puts("Wi-Fi: ");
        term_puts(vos_net_status_text());
        term_puts("\n");
    } else if (strcmp(cmd, "ntp") == 0) {
        vos_net_sync_ntp_now();
        term_puts("NTP: ");
        term_puts(vos_net_ntp_status_text());
        term_puts("\n");
    } else if (strcmp(cmd, "shot") == 0) {
        char path[VOS_FS_MAX_PATH];
        if (wm_take_screenshot(path, sizeof(path))) {
            term_puts("Saved ");
            term_puts(path);
            term_puts("\n");
        } else {
            term_puts("Screenshot failed (check SD).\n");
        }
    } else if (strcmp(cmd, "ftp") == 0) {
        if (strcmp(arg, "start") == 0) {
            (void)vos_ftp_start();
        } else if (strcmp(arg, "stop") == 0) {
            vos_ftp_stop();
        }
        term_puts(vos_ftp_status_text());
        term_puts("\n");
    } else if (strcmp(cmd, "log") == 0) {
        if (strcmp(arg, "on") == 0) vos_log_set_enabled(true);
        else if (strcmp(arg, "off") == 0) vos_log_set_enabled(false);
        term_puts(vos_log_is_enabled() ? "USB debug log: ON\n" : "USB debug log: OFF\n");
    } else if (strcmp(cmd, "free") == 0) {
        vos_hw_info_t hw;
        hal_get_hw_info(&hw);
        size_t tot = 0, fr = 0;
        vos_py_mem_info(&tot, &fr);
        char out[64];
        snprintf(out, sizeof(out), "PSRAM: %u KB | PyHeap: %u/%u KB free\n",
                 (unsigned)(hw.psram_bytes / 1024u), (unsigned)(fr / 1024u), (unsigned)(tot / 1024u));
        term_puts(out);
    } else if (strcmp(cmd, "open") == 0) {
        if (!arg[0] || !wm_open_app(arg)) {
            term_puts("Unknown app id.\n");
        }
    } else {
        term_puts("Unknown cmd. Try 'help' or 'python'.\n");
    }
}

static void term_exec_python_line(const char *line) {
    if (!s_term.in_multi && (strcmp(line, "shell") == 0 || strcmp(line, "exit()") == 0 || strcmp(line, "quit()") == 0)) {
        term_puts(">>> ");
        term_puts(line);
        term_puts("\nSwitched to Shell ('python' for REPL)\n");
        s_term.python_mode = false;
        return;
    }

    term_puts(s_term.in_multi ? "... " : ">>> ");
    term_puts(line);
    term_puts("\n");

    if (!s_term.in_multi) {
        if (!line[0]) return;
        snprintf(s_term.multi, sizeof(s_term.multi), "%s", line);
        s_term.multi_len = strlen(s_term.multi);
        if (vos_py_repl_needs_more(s_term.multi)) {
            s_term.in_multi = true;
            return;
        }
        vos_py_exec_repl(s_term.multi);
        s_term.multi[0] = '\0';
        s_term.multi_len = 0;
    } else {
        if (line[0] == '\0') {
            /* Blank line finishes multi-line block */
            s_term.in_multi = false;
            vos_py_exec_repl(s_term.multi);
            s_term.multi[0] = '\0';
            s_term.multi_len = 0;
            return;
        }
        size_t l = strlen(line);
        if (s_term.multi_len + l + 2 < sizeof(s_term.multi)) {
            s_term.multi[s_term.multi_len++] = '\n';
            memcpy(s_term.multi + s_term.multi_len, line, l);
            s_term.multi_len += l;
            s_term.multi[s_term.multi_len] = '\0';
        }
    }
}

static void term_modal_run_cb(const char *path, void *ctx) {
    (void)ctx;
    app_terminal_run_py(path);
}

static void term_open(vos_window_t *win) {
    term_ensure_init();
    win->user_data = &s_term;
}

static void term_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    term_ensure_init();

    /* Top toolbar */
    gfx_button((int16_t)(cx + 3),   (int16_t)(cy + 2), 54, 15, "Python", th, s_term.python_mode, s_term.python_mode);
    gfx_button((int16_t)(cx + 60),  (int16_t)(cy + 2), 48, 15, "Shell",  th, !s_term.python_mode, !s_term.python_mode);
    gfx_button((int16_t)(cx + 111), (int16_t)(cy + 2), 58, 15, "Run.py", th, false, false);
    gfx_button((int16_t)(cx + 172), (int16_t)(cy + 2), 44, 15, "Reset",  th, false, false);
    gfx_button((int16_t)(cx + cw - 36), (int16_t)(cy + 2), 33, 15, "Clr", th, false, false);

    /* Dark retro console pane */
    int16_t tx = (int16_t)(cx + 3);
    int16_t ty = (int16_t)(cy + 20);
    int16_t tw = (int16_t)(cw - 6);
    int16_t thh = (int16_t)(ch - 23);
    vos_color_t bg = vos_rgb(10, 14, 18);
    vos_color_t fg = s_term.python_mode ? vos_rgb(120, 245, 165) : vos_rgb(235, 215, 130);
    gfx_panel_sunken(tx, ty, tw, thh, th, bg);

    int vis_rows = (thh - 6) / 10;
    if (vis_rows < 2) vis_rows = 2;
    int hist_rows = vis_rows - 1; /* Reserve bottom line for active prompt */

    int total = s_term.line_count;
    int max_scroll = total > hist_rows ? (total - hist_rows) : 0;
    if (s_term.scroll_back > max_scroll) s_term.scroll_back = max_scroll;
    if (s_term.scroll_back < 0) s_term.scroll_back = 0;

    int end_idx = total - s_term.scroll_back;
    int start_idx = end_idx - hist_rows;
    if (start_idx < 0) start_idx = 0;

    int max_cols = (tw - 8) / 8;
    if (max_cols < 1) max_cols = 1;
    if (max_cols > TERM_LINE_COLS) max_cols = TERM_LINE_COLS;

    int16_t y = (int16_t)(ty + 4);
    for (int i = start_idx; i < end_idx; i++) {
        char clip[TERM_LINE_COLS + 1];
        snprintf(clip, sizeof(clip), "%.*s", max_cols, s_term.lines[i]);
        gfx_text((int16_t)(tx + 4), y, clip, fg);
        y = (int16_t)(y + 10);
    }

    /* Active prompt line at bottom */
    char prompt_line[TERM_INPUT_MAX + 32];
    if (s_term.python_mode) {
        snprintf(prompt_line, sizeof(prompt_line), "%s%s", s_term.in_multi ? "... " : ">>> ", s_term.input);
    } else {
        snprintf(prompt_line, sizeof(prompt_line), "%.12s> %s", s_term.cwd, s_term.input);
    }

    /* Horizontal scroll of prompt if longer than visible width */
    size_t plen = strlen(prompt_line);
    const char *show = prompt_line;
    if ((int)plen >= max_cols) {
        show = prompt_line + (plen - (size_t)(max_cols - 1));
    }
    int16_t py = (int16_t)(ty + thh - 12);
    gfx_text((int16_t)(tx + 4), py, show, vos_rgb(245, 252, 255));

    if (((hal_millis() / 450u) & 1u) == 0) {
        int16_t cur_x = (int16_t)(tx + 4 + (int)strlen(show) * 8);
        if (cur_x < tx + tw - 6) {
            gfx_fill_rect(cur_x, py, 6, 8, th->accent);
        }
    }
}

static void term_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    (void)ch;
    term_ensure_init();

    if (evt->type == VOS_EVT_MOUSE_WHEEL) {
        s_term.scroll_back += (evt->wheel > 0) ? 3 : -3;
        if (s_term.scroll_back < 0) s_term.scroll_back = 0;
        return;
    }

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_py  = { (int16_t)(cx + 3),       (int16_t)(cy + 2), 54, 15 };
        vos_rect_t r_sh  = { (int16_t)(cx + 60),      (int16_t)(cy + 2), 48, 15 };
        vos_rect_t r_run = { (int16_t)(cx + 111),     (int16_t)(cy + 2), 58, 15 };
        vos_rect_t r_rst = { (int16_t)(cx + 172),     (int16_t)(cy + 2), 44, 15 };
        vos_rect_t r_clr = { (int16_t)(cx + cw - 36), (int16_t)(cy + 2), 33, 15 };
        if (vos_rect_contains(r_py, evt->x, evt->y)) {
            s_term.python_mode = true;
            hal_beep(980, 14);
            return;
        }
        if (vos_rect_contains(r_sh, evt->x, evt->y)) {
            s_term.python_mode = false;
            s_term.in_multi = false;
            hal_beep(784, 14);
            return;
        }
        if (vos_rect_contains(r_run, evt->x, evt->y)) {
            modal_open_file("Run Python Script", "/Python", ".py", term_modal_run_cb, NULL);
            return;
        }
        if (vos_rect_contains(r_rst, evt->x, evt->y)) {
            vos_py_reset(NULL);
            s_term.in_multi = false;
            s_term.multi_len = 0;
            term_puts("\n--- MicroPython VM Reset ---\n");
            hal_beep(660, 22);
            return;
        }
        if (vos_rect_contains(r_clr, evt->x, evt->y)) {
            term_clear();
            hal_beep(520, 14);
            return;
        }
        return;
    }

    if (evt->type == VOS_EVT_KEY_DOWN) {
        /* Ctrl+C cancels current input / multi-line block */
        if ((evt->mods & 0x02u) && (evt->key == 'c' || evt->key == 'C')) {
            s_term.input[0] = '\0';
            s_term.input_len = 0;
            s_term.in_multi = false;
            s_term.multi_len = 0;
            term_puts("^C\n");
            hal_beep(440, 18);
            return;
        }
        /* Ctrl+L clears screen */
        if ((evt->mods & 0x02u) && (evt->key == 'l' || evt->key == 'L')) {
            term_clear();
            return;
        }
        if (evt->key == VOS_KEY_PGUP) {
            s_term.scroll_back += 6;
            return;
        }
        if (evt->key == VOS_KEY_PGDN) {
            s_term.scroll_back -= 6;
            if (s_term.scroll_back < 0) s_term.scroll_back = 0;
            return;
        }
        if (evt->key == VOS_KEY_UP && s_term.hist_count > 0) {
            if (s_term.hist_pos < 0) s_term.hist_pos = s_term.hist_count - 1;
            else if (s_term.hist_pos > 0) s_term.hist_pos--;
            snprintf(s_term.input, sizeof(s_term.input), "%s", s_term.history[s_term.hist_pos]);
            s_term.input_len = strlen(s_term.input);
            return;
        }
        if (evt->key == VOS_KEY_DOWN && s_term.hist_count > 0 && s_term.hist_pos >= 0) {
            if (s_term.hist_pos + 1 < s_term.hist_count) {
                s_term.hist_pos++;
                snprintf(s_term.input, sizeof(s_term.input), "%s", s_term.history[s_term.hist_pos]);
            } else {
                s_term.hist_pos = -1;
                s_term.input[0] = '\0';
            }
            s_term.input_len = strlen(s_term.input);
            return;
        }
        if (evt->key == VOS_KEY_BACKSPACE) {
            if (s_term.input_len > 0) s_term.input[--s_term.input_len] = '\0';
            return;
        }
        if (evt->key == VOS_KEY_TAB) {
            /* 2-space indent in Python mode */
            for (int k = 0; k < 2 && s_term.input_len + 1 < TERM_INPUT_MAX; k++) {
                s_term.input[s_term.input_len++] = ' ';
                s_term.input[s_term.input_len] = '\0';
            }
            return;
        }
        if (evt->key == VOS_KEY_ENTER) {
            char line[TERM_INPUT_MAX];
            snprintf(line, sizeof(line), "%s", s_term.input);
            s_term.input[0] = '\0';
            s_term.input_len = 0;
            if (line[0]) term_add_history(line);
            if (s_term.python_mode) {
                term_exec_python_line(line);
            } else {
                term_exec_shell(line);
            }
            return;
        }
        if (evt->key >= 32 && evt->key <= 126) {
            if (s_term.input_len + 1 < TERM_INPUT_MAX) {
                s_term.input[s_term.input_len++] = (char)evt->key;
                s_term.input[s_term.input_len] = '\0';
            }
        }
    }
}

static const vos_app_desc_t s_terminal_app = {
    .id          = "terminal",
    .name        = "Terminal",
    .short_label = "Term",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 292,
    .default_h   = 226,
    .on_open     = term_open,
    .on_close    = NULL,
    .on_draw     = term_draw,
    .on_event    = term_event
};

const vos_app_desc_t *app_terminal_desc(void) {
    return &s_terminal_app;
}
