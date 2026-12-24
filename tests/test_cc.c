#include "cc/vos_cc.h"
#include "core/vos_fs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int s_pass = 0;
static int s_fail = 0;

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL %s:%d: %s\n", __func__, __LINE__, #cond); \
        s_fail++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_INT(exp, act) do { \
    int _e = (exp), _a = (act); \
    if (_e != _a) { \
        fprintf(stderr, "  FAIL %s:%d: expected %d, got %d\n", __func__, __LINE__, _e, _a); \
        s_fail++; \
        return; \
    } \
} while (0)

typedef struct {
    char buf[2048];
    size_t len;
} out_cap_t;

static void cap_cb(const char *s, void *ctx) {
    out_cap_t *c = (out_cap_t *)ctx;
    if (!s || !c) return;
    size_t n = strlen(s);
    if (c->len + n >= sizeof(c->buf)) n = sizeof(c->buf) - 1 - c->len;
    memcpy(c->buf + c->len, s, n);
    c->len += n;
    c->buf[c->len] = '\0';
}

static void test_compile_run_and_printf(void) {
    out_cap_t cap = {0};
    bool ok = false;
    const char *src =
        "#include <stdio.h>\n"
        "#include <vos.h>\n"
        "int fib(int n) { return n <= 1 ? n : fib(n-1) + fib(n-2); }\n"
        "int main() {\n"
        "    int v = fib(10);\n"
        "    printf(\"fib10=%d rgb=0x%04x\\n\", v, vos_rgb(255, 0, 0));\n"
        "    return v;\n"
        "}\n";
    int rc = vos_cc_run_source(src, "fib.c", cap_cb, &cap, &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ_INT(55, rc);
    ASSERT_TRUE(strstr(cap.buf, "fib10=55 rgb=0xf800") != NULL);
    s_pass++;
    printf("  PASS %s\n", __func__);
}

static void test_file_hooks_and_run_from_sd(void) {
    char tmpl[] = "/tmp/vos_cc_test_XXXXXX";
    char *root = mkdtemp(tmpl);
    ASSERT_TRUE(root != NULL);
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_init(root));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    const char *src =
        "#include <stdio.h>\n"
        "#include <string.h>\n"
        "#include <vos.h>\n"
        "int main() {\n"
        "    char out[64];\n"
        "    const char *msg = \"hello_vos_cc\";\n"
        "    int w = vos_write_file(\"/C/data.txt\", msg, (int)strlen(msg));\n"
        "    int r = vos_read_file(\"/C/data.txt\", out, sizeof(out));\n"
        "    printf(\"w=%d r=%d txt=%s\\n\", w, r, out);\n"
        "    return (strcmp(out, msg) == 0) ? 42 : 1;\n"
        "}\n";
    vos_file_t *f = NULL;
    size_t wr = 0;
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_open("/C/rw.c", VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_write(f, src, strlen(src), &wr));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_close(f));

    out_cap_t cap = {0};
    bool ok = false;
    int rc = vos_cc_run_file("/C/rw.c", 0, NULL, cap_cb, &cap, &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ_INT(42, rc);
    ASSERT_TRUE(strstr(cap.buf, "txt=hello_vos_cc") != NULL);

    vos_fs_unmount();
    char rm_cmd[256];
    snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", root);
    int r = system(rm_cmd);
    (void)r;

    s_pass++;
    printf("  PASS %s\n", __func__);
}

static void test_ui_api_and_compile_error(void) {
    out_cap_t cap = {0};
    bool ok = false;
    const char *ui_src =
        "#include <vos.h>\n"
        "int main() {\n"
        "    int opened = vos_ui_open(\"Test\", 200, 140);\n"
        "    vos_clear(VOS_BLACK);\n"
        "    vos_fill_circle(50, 50, 10, VOS_CYAN);\n"
        "    int clicked = vos_button(10, 10, 60, 20, \"OK\");\n"
        "    vos_ui_present();\n"
        "    vos_ui_close();\n"
        "    return opened == 1 && clicked == 0 ? 7 : 0;\n"
        "}\n";
    int rc = vos_cc_run_source(ui_src, "ui.c", cap_cb, &cap, &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ_INT(7, rc);

    /* Syntax error should fail gracefully with diagnostic output */
    out_cap_t ecap = {0};
    bool eok = true;
    int erc = vos_cc_run_source("int main() { broken syntax ??? }", "bad.c", cap_cb, &ecap, &eok);
    ASSERT_TRUE(!eok);
    ASSERT_EQ_INT(-1, erc);
    ASSERT_TRUE(ecap.len > 0);

    s_pass++;
    printf("  PASS %s\n", __func__);
}

int main(void) {
    printf("Running V OS C compiler & UI hook tests...\n");
    test_compile_run_and_printf();
    test_file_hooks_and_run_from_sd();
    test_ui_api_and_compile_error();
    printf("\nResult: %d/%d passed\n", s_pass, s_pass + s_fail);
    return s_fail ? 1 : 0;
}
