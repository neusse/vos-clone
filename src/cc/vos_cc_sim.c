/* Simulator & host-test C compiler backend:
 * Compiles user .c source using host gcc into a temporary shared object (.so)
 * exposing the exact same V OS C API & UI hooks as the RP2350 native pshell-cc
 * backend, then loads and executes main() via dlopen/dlsym in-process. */

#define _GNU_SOURCE
#include "cc/vos_cc.h"
#include "core/vos_fs.h"

#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint32_t s_build_seq = 0;

bool vos_cc_is_native_arm(void) {
    return false;
}

const char *vos_cc_backend_name(void) {
    return "Host Native C (gcc/dlopen)";
}

static const char *VOS_C_PRELUDE =
    "#include <stdio.h>\n"
    "#include <stdlib.h>\n"
    "#include <stdint.h>\n"
    "#include <stdbool.h>\n"
    "#include <string.h>\n"
    "#include <math.h>\n"
    "#define TRUE 1\n"
    "#define FALSE 0\n"
    "#define VOS_BLACK   0x0000\n"
    "#define VOS_WHITE   0xFFFF\n"
    "#define VOS_RED     0xF800\n"
    "#define VOS_GREEN   0x07E0\n"
    "#define VOS_BLUE    0x001F\n"
    "#define VOS_YELLOW  0xFFE0\n"
    "#define VOS_CYAN    0x07FF\n"
    "#define VOS_MAGENTA 0xF81F\n"
    "#define VOS_GRAY    0x8410\n"
    "#define VOS_DARK    0x18E3\n"
    "#define VOS_KEY_UP        0xB5\n"
    "#define VOS_KEY_DOWN      0xB6\n"
    "#define VOS_KEY_LEFT      0xB4\n"
    "#define VOS_KEY_RIGHT     0xB7\n"
    "#define VOS_KEY_ENTER     0x0A\n"
    "#define VOS_KEY_ESC       0xB1\n"
    "#define VOS_KEY_BACKSPACE 0x08\n"
    "#define VOS_KEY_TAB       0x09\n"
    "extern int  vos_cc_printf(const char *fmt, ...);\n"
    "extern int  vos_cc_api_millis(void);\n"
    "extern void vos_cc_api_sleep(int ms);\n"
    "extern void vos_cc_api_beep(int freq_hz, int ms);\n"
    "extern int  vos_cc_api_battery(void);\n"
    "extern int  vos_cc_api_wifi_ok(void);\n"
    "extern int  vos_cc_api_rand(void);\n"
    "extern int  vos_cc_api_read_file(const char *path, char *buf, int max_len);\n"
    "extern int  vos_cc_api_write_file(const char *path, const char *buf, int len);\n"
    "extern int  vos_cc_api_screenshot(void);\n"
    "extern int  vos_cc_api_ui_open(const char *title, int w, int h);\n"
    "extern void vos_cc_api_ui_close(void);\n"
    "extern int  vos_cc_api_ui_running(void);\n"
    "extern void vos_cc_api_ui_present(void);\n"
    "extern int  vos_cc_api_win_w(void);\n"
    "extern int  vos_cc_api_win_h(void);\n"
    "extern int  vos_cc_api_rgb(int r, int g, int b);\n"
    "extern void vos_cc_api_clear(int color);\n"
    "extern void vos_cc_api_pixel(int x, int y, int color);\n"
    "extern void vos_cc_api_line(int x0, int y0, int x1, int y1, int color);\n"
    "extern void vos_cc_api_rect(int x, int y, int w, int h, int color);\n"
    "extern void vos_cc_api_fill_rect(int x, int y, int w, int h, int color);\n"
    "extern void vos_cc_api_circle(int cx, int cy, int r, int color);\n"
    "extern void vos_cc_api_fill_circle(int cx, int cy, int r, int color);\n"
    "extern void vos_cc_api_text(int x, int y, const char *s, int color);\n"
    "extern void vos_cc_api_panel(int x, int y, int w, int h, int sunken);\n"
    "extern int  vos_cc_api_button(int x, int y, int w, int h, const char *label);\n"
    "extern int  vos_cc_api_mouse_x(void);\n"
    "extern int  vos_cc_api_mouse_y(void);\n"
    "extern int  vos_cc_api_mouse_down(void);\n"
    "extern int  vos_cc_api_mouse_clicked(void);\n"
    "extern int  vos_cc_api_key(void);\n"
    "#define printf            vos_cc_printf\n"
    "#define sleep_ms          vos_cc_api_sleep\n"
    "#define vos_millis        vos_cc_api_millis\n"
    "#define vos_sleep         vos_cc_api_sleep\n"
    "#define vos_beep          vos_cc_api_beep\n"
    "#define vos_battery       vos_cc_api_battery\n"
    "#define vos_wifi_ok       vos_cc_api_wifi_ok\n"
    "#define vos_rand          vos_cc_api_rand\n"
    "#define vos_read_file     vos_cc_api_read_file\n"
    "#define vos_write_file    vos_cc_api_write_file\n"
    "#define vos_screenshot    vos_cc_api_screenshot\n"
    "#define vos_ui_open       vos_cc_api_ui_open\n"
    "#define vos_ui_close      vos_cc_api_ui_close\n"
    "#define vos_ui_running    vos_cc_api_ui_running\n"
    "#define vos_ui_present    vos_cc_api_ui_present\n"
    "#define vos_win_w         vos_cc_api_win_w\n"
    "#define vos_win_h         vos_cc_api_win_h\n"
    "#define vos_rgb           vos_cc_api_rgb\n"
    "#define vos_clear         vos_cc_api_clear\n"
    "#define vos_pixel         vos_cc_api_pixel\n"
    "#define vos_line          vos_cc_api_line\n"
    "#define vos_rect          vos_cc_api_rect\n"
    "#define vos_fill_rect     vos_cc_api_fill_rect\n"
    "#define vos_circle        vos_cc_api_circle\n"
    "#define vos_fill_circle   vos_cc_api_fill_circle\n"
    "#define vos_text          vos_cc_api_text\n"
    "#define vos_panel         vos_cc_api_panel\n"
    "#define vos_button        vos_cc_api_button\n"
    "#define vos_mouse_x       vos_cc_api_mouse_x\n"
    "#define vos_mouse_y       vos_cc_api_mouse_y\n"
    "#define vos_mouse_down    vos_cc_api_mouse_down\n"
    "#define vos_mouse_clicked vos_cc_api_mouse_clicked\n"
    "#define vos_key           vos_cc_api_key\n"
    "#define main              vos_user_main\n";

/* Strip #include <vos.h> / #include "vos.h" lines since prelude already declares them */
static void write_filtered_source(FILE *fp, const char *src) {
    const char *p = src;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p + 1) : strlen(p);
        const char *s = p;
        while (*s == ' ' || *s == '\t') s++;
        if (strncmp(s, "#include", 8) == 0 &&
            (strstr(s, "vos.h") != NULL && (!nl || strstr(s, "vos.h") < nl))) {
            fputs("/* #include <vos.h> */\n", fp);
        } else {
            fwrite(p, 1, len, fp);
        }
        p += len;
    }
}

static int run_source_impl(const char *source, const char *name,
                           int argc, char **argv,
                           vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok) {
    if (out_ok) *out_ok = false;
    vos_cc_rt_begin(out_fn, out_ctx);

    unsigned seq = ++s_build_seq;
    pid_t pid = getpid();
    char src_path[128], so_path[128], err_path[128];
    snprintf(src_path, sizeof(src_path), "/tmp/vos_cc_%d_%u.c", (int)pid, seq);
    snprintf(so_path,  sizeof(so_path),  "/tmp/vos_cc_%d_%u.so", (int)pid, seq);
    snprintf(err_path, sizeof(err_path), "/tmp/vos_cc_%d_%u.err", (int)pid, seq);

    FILE *fp = fopen(src_path, "wb");
    if (!fp) {
        vos_cc_printf("cc: failed to create temp source\n");
        vos_cc_rt_end();
        return -1;
    }
    fputs(VOS_C_PRELUDE, fp);
    fprintf(fp, "#line 1 \"%s\"\n", (name && name[0]) ? name : "prog.c");
    write_filtered_source(fp, source);
    fclose(fp);

    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "gcc -shared -fPIC -O1 -Wno-implicit-function-declaration -Wno-return-type "
             "-o '%s' '%s' -lm 2>'%s'",
             so_path, src_path, err_path);
    int rc = system(cmd);
    if (rc != 0) {
        FILE *ef = fopen(err_path, "rb");
        if (ef) {
            char line[256];
            int shown = 0;
            while (fgets(line, sizeof(line), ef) && shown < 16) {
                vos_cc_puts_raw(line);
                shown++;
            }
            fclose(ef);
        } else {
            vos_cc_printf("cc: compile failed (rc=%d)\n", rc);
        }
        unlink(src_path);
        unlink(so_path);
        unlink(err_path);
        vos_cc_rt_end();
        return -1;
    }

    void *handle = dlopen(so_path, RTLD_NOW);
    if (!handle) {
        vos_cc_printf("cc: load error: %s\n", dlerror());
        unlink(src_path);
        unlink(so_path);
        unlink(err_path);
        vos_cc_rt_end();
        return -1;
    }

    typedef int (*user_main_fn)(int, char **);
    user_main_fn entry = (user_main_fn)dlsym(handle, "vos_user_main");
    int exit_code = -1;
    if (!entry) {
        vos_cc_printf("cc: main() not defined\n");
    } else {
        char *default_argv[2] = { (char *)(name ? name : "prog.c"), NULL };
        int use_argc = (argc > 0 && argv) ? argc : 1;
        char **use_argv = (argc > 0 && argv) ? argv : default_argv;
        exit_code = entry(use_argc, use_argv);
        if (out_ok) *out_ok = true;
    }

    dlclose(handle);
    unlink(src_path);
    unlink(so_path);
    unlink(err_path);
    vos_cc_rt_end();
    return exit_code;
}

int vos_cc_run_source(const char *source, const char *name,
                      vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok) {
    if (!source) {
        if (out_ok) *out_ok = false;
        return -1;
    }
    return run_source_impl(source, name, 0, NULL, out_fn, out_ctx, out_ok);
}

int vos_cc_run_file(const char *path, int argc, char **argv,
                    vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok) {
    if (out_ok) *out_ok = false;
    if (!path || !path[0]) return -1;

    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) != VOS_FS_OK || st.is_dir) {
        vos_cc_rt_begin(out_fn, out_ctx);
        vos_cc_printf("cc: cannot open %s\n", path);
        vos_cc_rt_end();
        return -1;
    }
    if (st.size > 65536u) {
        vos_cc_rt_begin(out_fn, out_ctx);
        vos_cc_printf("cc: source too large (%u B)\n", (unsigned)st.size);
        vos_cc_rt_end();
        return -1;
    }

    char *buf = (char *)malloc(st.size + 1u);
    if (!buf) return -1;
    vos_file_t *f = NULL;
    size_t got = 0;
    if (vos_fs_open(path, VOS_FS_READ, &f) != VOS_FS_OK) {
        free(buf);
        return -1;
    }
    vos_fs_err_t err = vos_fs_read(f, buf, st.size, &got);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        free(buf);
        return -1;
    }
    buf[got] = '\0';

    int rc = run_source_impl(buf, path, argc, argv, out_fn, out_ctx, out_ok);
    free(buf);
    return rc;
}
