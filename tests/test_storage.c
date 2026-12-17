#include "core/vos_fs.h"
#include "core/vos_config.h"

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
    snprintf(cfg.startup_app, sizeof(cfg.startup_app), "/Apps/counter.vs");
    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "MyHomeWiFi");
    snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "secret=123");
    ASSERT_EQ_INT(VOS_FS_OK, vos_config_save(&cfg));

    vos_config_t loaded;
    ASSERT_EQ_INT(VOS_FS_OK, vos_config_load(&loaded));
    ASSERT_EQ_INT(2, loaded.theme_index);
    ASSERT_EQ_INT(144, loaded.backlight);
    ASSERT_TRUE(!loaded.sound_enabled);
    ASSERT_TRUE(loaded.cursor_mode);
    ASSERT_EQ_STR("/Apps/counter.vs", loaded.startup_app);
    ASSERT_EQ_STR("MyHomeWiFi", loaded.wifi_ssid);
    ASSERT_EQ_STR("secret=123", loaded.wifi_pass);

    /* Hand-edited INI with comments, whitespace, unknown keys, and out-of-range values */
    const char *raw_ini =
        "# V OS user settings\n"
        "  theme = 99 \n"
        "backlight = 5\n"
        "sound = 1\n"
        "unknown_key = hello\n";
    vos_file_t *f = NULL;
    size_t n = 0;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open(VOS_CONFIG_PATH, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_write(f, raw_ini, strlen(raw_ini), &n));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));

    ASSERT_EQ_INT(VOS_FS_OK, vos_config_load(&loaded));
    ASSERT_EQ_INT(3, loaded.theme_index);  /* clamped to max valid theme index (VOS_THEME_COUNT-1) */
    ASSERT_EQ_INT(20, loaded.backlight);   /* clamped to safe minimum 20 */
    ASSERT_TRUE(loaded.sound_enabled);

    cleanup_temp_root();
}

int main(void) {
    printf("Running V OS storage & config tests...\n");
    RUN_TEST(test_path_normalization_and_jail_escape);
    RUN_TEST(test_unmounted_returns_no_media);
    RUN_TEST(test_mount_and_ensure_storage_root_layout);
    RUN_TEST(test_file_write_read_seek_rename_remove_and_lfn);
    RUN_TEST(test_config_defaults_save_load_and_clamping);

    printf("\nResult: %d/%d passed\n", s_tests_run - s_tests_failed, s_tests_run);
    return (s_tests_failed == 0) ? 0 : 1;
}
