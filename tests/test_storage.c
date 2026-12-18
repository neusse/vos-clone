#include "core/vos_fs.h"
#include "core/vos_config.h"
#include "core/vos_net.h"
#include "core/vos_screenshot.h"
#include "core/vos_ftp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int s_tests_run = 0;
static int s_tests_failed = 0;

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        s_tests_failed++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_INT(expected, actual) do { \
    long long _e = (long long)(expected); \
    long long _a = (long long)(actual); \
    if (_e != _a) { \
        fprintf(stderr, "  FAIL %s:%d: expected %lld, got %lld (%s)\n", \
                __FILE__, __LINE__, _e, _a, #actual); \
        s_tests_failed++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_STR(expected, actual) do { \
    if (strcmp((expected), (actual)) != 0) { \
        fprintf(stderr, "  FAIL %s:%d: expected \"%s\", got \"%s\"\n", \
                __FILE__, __LINE__, (expected), (actual)); \
        s_tests_failed++; \
        return; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int _before = s_tests_failed; \
    s_tests_run++; \
    fn(); \
    if (s_tests_failed == _before) { \
        printf("  PASS %s\n", #fn); \
    } \
} while (0)

static char s_tmp_root[256];

static void setup_temp_root(void) {
    snprintf(s_tmp_root, sizeof(s_tmp_root), "/tmp/vos_fs_test_%d_%d", (int)getpid(), s_tests_run);
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", s_tmp_root);
    int rc = system(cmd);
    ASSERT_EQ_INT(0, rc);
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_init(s_tmp_root));
}

static void cleanup_temp_root(void) {
    vos_fs_unmount();
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", s_tmp_root);
    int rc = system(cmd);
    (void)rc;
}

static void test_path_normalization_and_jail_escape(void) {
    char out[VOS_FS_MAX_PATH];

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_normalize_path("/", out, sizeof(out)));
    ASSERT_EQ_STR("/", out);

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_normalize_path("Apps//counter.vs", out, sizeof(out)));
    ASSERT_EQ_STR("/Apps/counter.vs", out);

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_normalize_path("/Notes/./hello.txt/", out, sizeof(out)));
    ASSERT_EQ_STR("/Notes/hello.txt", out);

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_normalize_path("/Apps/sub/../demo.vs", out, sizeof(out)));
    ASSERT_EQ_STR("/Apps/demo.vs", out);

    /* Reject traversal attempts escaping Storage Root */
    ASSERT_EQ_INT(VOS_FS_ERR_INVALID_PATH, vos_fs_normalize_path("/../etc/passwd", out, sizeof(out)));
    ASSERT_EQ_INT(VOS_FS_ERR_INVALID_PATH, vos_fs_normalize_path("..", out, sizeof(out)));
    ASSERT_EQ_INT(VOS_FS_ERR_INVALID_PATH, vos_fs_normalize_path("/Apps/../../secret", out, sizeof(out)));
    ASSERT_EQ_INT(VOS_FS_ERR_INVALID_PATH, vos_fs_normalize_path("", out, sizeof(out)));
    ASSERT_EQ_INT(VOS_FS_ERR_INVALID_PATH, vos_fs_normalize_path(NULL, out, sizeof(out)));
}

static void test_unmounted_returns_no_media(void) {
    setup_temp_root();
    vos_fs_unmount();
    ASSERT_TRUE(!vos_fs_is_mounted());

    vos_file_t *f = NULL;
    vos_fs_stat_t st;
    ASSERT_EQ_INT(VOS_FS_ERR_NO_MEDIA, vos_fs_open("/Notes/test.txt", VOS_FS_READ, &f));
    ASSERT_EQ_INT(VOS_FS_ERR_NO_MEDIA, vos_fs_stat("/Apps", &st));

    cleanup_temp_root();
}

static void test_mount_and_ensure_storage_root_layout(void) {
    setup_temp_root();
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_TRUE(vos_fs_is_mounted());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    static const char *DIRS[] = {
        "/Apps", "/Notes", "/Sheets", "/Draw", "/Images", "/Music", "/System"
    };
    for (size_t i = 0; i < sizeof(DIRS) / sizeof(DIRS[0]); i++) {
        vos_fs_stat_t st;
        ASSERT_EQ_INT(VOS_FS_OK, vos_fs_stat(DIRS[i], &st));
        ASSERT_TRUE(st.is_dir);
    }

    cleanup_temp_root();
}

static void test_file_write_read_seek_rename_remove_and_lfn(void) {
    setup_temp_root();
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    const char *long_path = "/Apps/my_long_vscript_example_program_01.vs";
    const char *payload = "app \"Counter\"\nwindow 200, 140\n";
    vos_file_t *f = NULL;
    size_t n = 0;

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open(long_path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_write(f, payload, strlen(payload), &n));
    ASSERT_EQ_INT((int)strlen(payload), (int)n);
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));

    /* Stat & read back with seek */
    vos_fs_stat_t st;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_stat(long_path, &st));
    ASSERT_TRUE(!st.is_dir);
    ASSERT_EQ_INT((int)strlen(payload), (int)st.size);

    char buf[64];
    memset(buf, 0, sizeof(buf));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open(long_path, VOS_FS_READ, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_seek(f, 4));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_read(f, buf, 9, &n));
    ASSERT_EQ_INT(9, (int)n);
    ASSERT_EQ_STR("\"Counter\"", buf);
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));

    /* Rename and verify directory enumeration */
    const char *renamed = "/Apps/counter_renamed.vs";
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_rename(long_path, renamed));
    ASSERT_EQ_INT(VOS_FS_ERR_NOT_FOUND, vos_fs_stat(long_path, &st));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_stat(renamed, &st));

    vos_dir_t *d = NULL;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_opendir("/Apps", &d));
    bool found = false;
    bool has = false;
    vos_fs_dirent_t ent;
    while (vos_fs_readdir(d, &ent, &has) == VOS_FS_OK && has) {
        if (strcmp(ent.name, "counter_renamed.vs") == 0) {
            found = true;
            ASSERT_TRUE(!ent.is_dir);
            ASSERT_EQ_INT((int)strlen(payload), (int)ent.size);
        }
    }
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_closedir(d));
    ASSERT_TRUE(found);

    /* Delete */
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_remove(renamed));
    ASSERT_EQ_INT(VOS_FS_ERR_NOT_FOUND, vos_fs_stat(renamed, &st));

    cleanup_temp_root();
}

static void test_config_defaults_save_load_and_clamping(void) {
    setup_temp_root();

    /* Unmounted: returns defaults cleanly */
    vos_config_t cfg;
    ASSERT_EQ_INT(VOS_FS_ERR_NO_MEDIA, vos_config_load(&cfg));
    ASSERT_EQ_INT(0, cfg.theme_index);
    ASSERT_EQ_INT(200, cfg.backlight);
    ASSERT_TRUE(cfg.sound_enabled);

    /* Mount, save custom config, reload */
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    cfg.theme_index = 2;
    cfg.backlight = 144;
    cfg.sound_enabled = false;
    cfg.cursor_mode = true;
    cfg.tz_offset_hours = -8;
    cfg.clock_24h = false;
    snprintf(cfg.startup_app, sizeof(cfg.startup_app), "/Apps/counter.vs");
    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "MyHomeWiFi");
    snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "secret=123");
    snprintf(cfg.ntp_server, sizeof(cfg.ntp_server), "time.cloudflare.com");
    ASSERT_EQ_INT(VOS_FS_OK, vos_config_save(&cfg));

    vos_config_t loaded;
    ASSERT_EQ_INT(VOS_FS_OK, vos_config_load(&loaded));
    ASSERT_EQ_INT(2, loaded.theme_index);
    ASSERT_EQ_INT(144, loaded.backlight);
    ASSERT_TRUE(!loaded.sound_enabled);
    ASSERT_TRUE(loaded.cursor_mode);
    ASSERT_EQ_INT(-8, (int)loaded.tz_offset_hours);
    ASSERT_TRUE(!loaded.clock_24h);
    ASSERT_EQ_STR("/Apps/counter.vs", loaded.startup_app);
    ASSERT_EQ_STR("MyHomeWiFi", loaded.wifi_ssid);
    ASSERT_EQ_STR("secret=123", loaded.wifi_pass);
    ASSERT_EQ_STR("time.cloudflare.com", loaded.ntp_server);

    /* Hand-edited INI with comments, whitespace, unknown keys, and out-of-range values */
    const char *raw_ini =
        "# V OS user settings\n"
        "  theme = 99 \n"
        "backlight = 5\n"
        "sound = 1\n"
        "tz_offset = -99\n"
        "unknown_key = hello\n";
    vos_file_t *f = NULL;
    size_t n = 0;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open(VOS_CONFIG_PATH, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_write(f, raw_ini, strlen(raw_ini), &n));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));

    ASSERT_EQ_INT(VOS_FS_OK, vos_config_load(&loaded));
    ASSERT_EQ_INT(3, loaded.theme_index);  /* clamped to max valid theme index (VOS_THEME_COUNT-1) */
    ASSERT_EQ_INT(20, loaded.backlight);   /* clamped to safe minimum 20 */
    ASSERT_EQ_INT(-12, (int)loaded.tz_offset_hours); /* clamped to UTC-12 */
    ASSERT_TRUE(loaded.sound_enabled);

    cleanup_temp_root();
}

static void test_ntp_parser_calendar_and_fattime(void) {
    /* 2024-02-29 23:45:10 UTC (leap day!) = Unix 1709250310 */
    const int64_t leap_epoch = 1709250310;
    vos_datetime_t dt;
    vos_time_epoch_to_datetime(leap_epoch, &dt);
    ASSERT_EQ_INT(2024, dt.year);
    ASSERT_EQ_INT(2, dt.month);
    ASSERT_EQ_INT(29, dt.day);
    ASSERT_EQ_INT(23, dt.hour);
    ASSERT_EQ_INT(45, dt.min);
    ASSERT_EQ_INT(10, dt.sec);
    ASSERT_EQ_INT(4, dt.wday); /* Thursday */

    /* Check FatFs packed timestamp */
    uint32_t fat = vos_time_fat_timestamp_from_dt(&dt);
    ASSERT_EQ_INT(2024 - 1980, (int)((fat >> 25) & 0x7Fu));
    ASSERT_EQ_INT(2,  (int)((fat >> 21) & 0x0Fu));
    ASSERT_EQ_INT(29, (int)((fat >> 16) & 0x1Fu));
    ASSERT_EQ_INT(23, (int)((fat >> 11) & 0x1Fu));
    ASSERT_EQ_INT(45, (int)((fat >> 5)  & 0x3Fu));
    ASSERT_EQ_INT(5,  (int)(fat & 0x1Fu)); /* 10 / 2 */

    /* Valid 48-byte NTP server response for leap_epoch */
    uint8_t pkt[48];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = (0u << 6) | (4u << 3) | 4u; /* LI=0, VN=4, Mode=4 (server) */
    pkt[1] = 2u;                         /* Stratum 2 */
    uint32_t ntp_sec = (uint32_t)((uint64_t)leap_epoch + 2208988800ULL);
    pkt[40] = (uint8_t)(ntp_sec >> 24);
    pkt[41] = (uint8_t)(ntp_sec >> 16);
    pkt[42] = (uint8_t)(ntp_sec >> 8);
    pkt[43] = (uint8_t)(ntp_sec & 0xFFu);

    int64_t parsed = 0;
    ASSERT_TRUE(vos_ntp_parse_packet(pkt, sizeof(pkt), &parsed));
    ASSERT_EQ_INT((int)leap_epoch, (int)parsed);

    /* Reject Kiss-o'-Death (stratum 0), truncated packet, and client mode */
    pkt[1] = 0u;
    ASSERT_TRUE(!vos_ntp_parse_packet(pkt, sizeof(pkt), &parsed));
    pkt[1] = 2u;
    ASSERT_TRUE(!vos_ntp_parse_packet(pkt, 40, &parsed));
    pkt[0] = 0x1Bu; /* Mode=3 (client) */
    ASSERT_TRUE(!vos_ntp_parse_packet(pkt, sizeof(pkt), &parsed));
}

static void test_screenshot_bmp_export(void) {
    setup_temp_root();
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    /* Small 4x2 synthetic RGB565 image:
     * (0,0) = pure Red (0xF800), (3,1) = pure Blue (0x001F) */
    uint16_t fb[4 * 2];
    memset(fb, 0, sizeof(fb));
    fb[0] = 0xF800u; /* top-left red */
    fb[7] = 0x001Fu; /* bottom-right blue */

    char path1[VOS_FS_MAX_PATH] = "";
    char path2[VOS_FS_MAX_PATH] = "";
    ASSERT_EQ_INT(VOS_FS_OK, vos_screenshot_save(fb, 4, 2, path1, sizeof(path1)));
    ASSERT_EQ_INT(VOS_FS_OK, vos_screenshot_save(fb, 4, 2, path2, sizeof(path2)));
    /* Must auto-increment instead of overwriting */
    ASSERT_TRUE(strcmp(path1, path2) != 0);

    vos_fs_stat_t st;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_stat(path1, &st));
    ASSERT_EQ_INT(54 + 4 * 2 * 3, (int)st.size);

    uint8_t bmp[54 + 4 * 2 * 3];
    vos_file_t *f = NULL;
    size_t n = 0;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open(path1, VOS_FS_READ, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_read(f, bmp, sizeof(bmp), &n));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));
    ASSERT_EQ_INT((int)sizeof(bmp), (int)n);

    /* Verify 'BM' header, 24-bpp, and bottom-up BGR pixel ordering */
    ASSERT_EQ_INT('B', bmp[0]);
    ASSERT_EQ_INT('M', bmp[1]);
    ASSERT_EQ_INT(24, bmp[28]);
    /* Bottom-right (3,1) is in row 0 of bottom-up BMP at offset 54 + 3*3 = 63: BGR=(255,0,0) */
    ASSERT_EQ_INT(255, bmp[63]);
    ASSERT_EQ_INT(0,   bmp[64]);
    ASSERT_EQ_INT(0,   bmp[65]);
    /* Top-left (0,0) is in row 1 of bottom-up BMP at offset 54 + 12 = 66: BGR=(0,0,255) */
    ASSERT_EQ_INT(0,   bmp[66]);
    ASSERT_EQ_INT(0,   bmp[67]);
    ASSERT_EQ_INT(255, bmp[68]);

    cleanup_temp_root();
}

typedef struct {
    char ctrl_out[4096];
    size_t ctrl_len;
    uint8_t data_out[4096];
    size_t data_len;
    bool data_connected;
    bool data_listening;
} mock_ftp_tr_t;

static void mock_ctrl_send(void *ctx, const char *data, size_t len) {
    mock_ftp_tr_t *m = (mock_ftp_tr_t *)ctx;
    for (size_t i = 0; i < len && m->ctrl_len + 1 < sizeof(m->ctrl_out); i++) {
        m->ctrl_out[m->ctrl_len++] = data[i];
    }
    m->ctrl_out[m->ctrl_len] = '\0';
}
static void mock_ctrl_close(void *ctx) { (void)ctx; }
static bool mock_data_listen(void *ctx, uint8_t ip[4], uint16_t *port) {
    mock_ftp_tr_t *m = (mock_ftp_tr_t *)ctx;
    ip[0] = 192; ip[1] = 168; ip[2] = 1; ip[3] = 50;
    *port = 50001;
    m->data_listening = true;
    m->data_connected = false;
    m->data_len = 0;
    return true;
}
static bool mock_data_is_conn(void *ctx) { return ((mock_ftp_tr_t *)ctx)->data_connected; }
static size_t mock_data_avail(void *ctx) { return ((mock_ftp_tr_t *)ctx)->data_connected ? 2048u : 0u; }
static bool mock_data_send(void *ctx, const uint8_t *data, size_t len) {
    mock_ftp_tr_t *m = (mock_ftp_tr_t *)ctx;
    if (m->data_len + len > sizeof(m->data_out)) return false;
    memcpy(m->data_out + m->data_len, data, len);
    m->data_len += len;
    return true;
}
static void mock_data_close(void *ctx) {
    mock_ftp_tr_t *m = (mock_ftp_tr_t *)ctx;
    m->data_connected = false;
    m->data_listening = false;
}

static void ftp_send_cmd(vos_ftp_session_t *s, mock_ftp_tr_t *m, const char *cmd) {
    m->ctrl_out[0] = '\0';
    m->ctrl_len = 0;
    vos_ftp_session_on_ctrl_rx(s, (const uint8_t *)cmd, strlen(cmd));
}

static void test_ftp_session_pasv_list_stor_retr_and_safety(void) {
    setup_temp_root();
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    mock_ftp_tr_t m;
    memset(&m, 0, sizeof(m));
    vos_ftp_transport_t tr = {
        .ctx = &m,
        .ctrl_send = mock_ctrl_send,
        .ctrl_close = mock_ctrl_close,
        .data_listen = mock_data_listen,
        .data_is_connected = mock_data_is_conn,
        .data_send_avail = mock_data_avail,
        .data_send = mock_data_send,
        .data_close = mock_data_close,
    };

    vos_ftp_session_t *s = vos_ftp_session_create(&tr);
    ASSERT_TRUE(s != NULL);
    ASSERT_TRUE(strstr(m.ctrl_out, "220 ") != NULL);

    /* Auth check */
    ftp_send_cmd(s, &m, "USER picocalc\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "331 ") != NULL);
    ftp_send_cmd(s, &m, "PASS wrong\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "530 ") != NULL);
    ftp_send_cmd(s, &m, "PASS picocalc\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "230 ") != NULL);

    /* PASV + LIST where client connects AFTER sending LIST (no 425 race!) */
    ftp_send_cmd(s, &m, "PASV\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "227 Entering Passive Mode (192,168,1,50,195,81)") != NULL);
    ftp_send_cmd(s, &m, "LIST\r\n");
    m.data_connected = true;
    vos_ftp_session_on_data_connected(s);
    ASSERT_TRUE(strstr(m.ctrl_out, "150 ") != NULL);
    ASSERT_TRUE(strstr(m.ctrl_out, "226 ") != NULL);
    m.data_out[m.data_len] = '\0';
    ASSERT_TRUE(strstr((char *)m.data_out, "Images") != NULL);
    ASSERT_TRUE(strstr((char *)m.data_out, "Python") != NULL);

    /* STOR upload into /Images/test.txt */
    ftp_send_cmd(s, &m, "CWD /Images\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "250 ") != NULL);
    ftp_send_cmd(s, &m, "PASV\r\n");
    m.data_connected = true;
    vos_ftp_session_on_data_connected(s);
    ftp_send_cmd(s, &m, "STOR test.txt\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "150 ") != NULL);
    const char *body = "HELLO_PICOCALC_FTP";
    vos_ftp_session_on_data_rx(s, (const uint8_t *)body, strlen(body));
    vos_ftp_session_on_data_eof(s);
    ASSERT_TRUE(strstr(m.ctrl_out, "226 ") != NULL);

    /* SIZE + RETR round-trip */
    ftp_send_cmd(s, &m, "SIZE test.txt\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "213 18") != NULL);
    ftp_send_cmd(s, &m, "PASV\r\n");
    m.data_connected = true;
    ftp_send_cmd(s, &m, "RETR test.txt\r\n");
    ASSERT_TRUE(strstr(m.ctrl_out, "226 ") != NULL);
    ASSERT_EQ_INT((int)strlen(body), (int)m.data_len);
    ASSERT_TRUE(memcmp(m.data_out, body, strlen(body)) == 0);
    ASSERT_EQ_INT(2, (int)vos_ftp_session_transfers(s));

    vos_ftp_session_destroy(s);
    cleanup_temp_root();
}

int main(void) {
    printf("Running V OS storage & config tests...\n");
    RUN_TEST(test_path_normalization_and_jail_escape);
    RUN_TEST(test_unmounted_returns_no_media);
    RUN_TEST(test_mount_and_ensure_storage_root_layout);
    RUN_TEST(test_file_write_read_seek_rename_remove_and_lfn);
    RUN_TEST(test_config_defaults_save_load_and_clamping);
    RUN_TEST(test_ntp_parser_calendar_and_fattime);
    RUN_TEST(test_screenshot_bmp_export);
    RUN_TEST(test_ftp_session_pasv_list_stor_retr_and_safety);

    printf("\nResult: %d/%d passed\n", s_tests_run - s_tests_failed, s_tests_run);
    return (s_tests_failed == 0) ? 0 : 1;
}
