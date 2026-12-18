#include "python/vos_py.h"
#include "core/vos_fs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int s_run = 0;
static int s_fail = 0;

static char s_out[4096];
static size_t s_out_len = 0;

static void capture_out(const char *data, size_t len, void *ctx) {
    (void)ctx;
    for (size_t i = 0; i < len && s_out_len + 1 < sizeof(s_out); i++) {
        s_out[s_out_len++] = data[i];
    }
    s_out[s_out_len] = '\0';
}

static void clear_out(void) {
    s_out[0] = '\0';
    s_out_len = 0;
}

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL %s:%d: %s (out='%s')\n", __FILE__, __LINE__, #cond, s_out); \
        s_fail++; return; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int prev = s_fail; s_run++; fn(); \
    if (s_fail == prev) printf("  PASS %s\n", #fn); \
} while (0)

static void test_repl_expr_math_json_and_fstrings(void) {
    clear_out();
    ASSERT_TRUE(vos_py_exec_repl("2 + 3 * 4"));
    ASSERT_TRUE(strstr(s_out, "14") != NULL);

    clear_out();
    ASSERT_TRUE(vos_py_exec_repl("import math, json; print(f'pi={round(math.pi, 2)}', json.dumps({'ok': True}))"));
    ASSERT_TRUE(strstr(s_out, "pi=3.14") != NULL);
    ASSERT_TRUE(strstr(s_out, "\"ok\": true") != NULL);
}

static void test_multiline_repl_detection_and_def(void) {
    ASSERT_TRUE(vos_py_repl_needs_more("def sq(x):"));
    ASSERT_TRUE(!vos_py_repl_needs_more("x = 42"));

    clear_out();
    ASSERT_TRUE(vos_py_exec_repl("def sq(x):\n    return x * x\n"));
    ASSERT_TRUE(vos_py_exec_repl("sq(9)"));
    ASSERT_TRUE(strstr(s_out, "81") != NULL);
}

static void test_vos_module_fs_and_run_py_file(void) {
    char tmpl[] = "/tmp/vos_py_test_XXXXXX";
    char *root = mkdtemp(tmpl);
    ASSERT_TRUE(root != NULL);

    ASSERT_TRUE(vos_fs_init(root) == VOS_FS_OK);
    ASSERT_TRUE(vos_fs_mount() == VOS_FS_OK);
    ASSERT_TRUE(vos_fs_ensure_layout() == VOS_FS_OK);

    clear_out();
    ASSERT_TRUE(vos_py_exec_file_str(
        "import vos\n"
        "vos.write('/Python/demo.py', 'print(\"FROM_SD\", 6 * 7)\\n')\n"
        "print('LS:', vos.ls('/Python'))\n",
        "<test>"
    ));
    ASSERT_TRUE(strstr(s_out, "demo.py") != NULL);

    clear_out();
    ASSERT_TRUE(vos_py_run_file("/Python/demo.py"));
    ASSERT_TRUE(strstr(s_out, "FROM_SD 42") != NULL);

    /* Test importing a single .py module from /Python/lib and a package with __init__.py */
    clear_out();
    ASSERT_TRUE(vos_py_exec_file_str(
        "import vos\n"
        "vos.write('/Python/lib/helper_mod.py', 'def triple(x):\\n    return x * 3\\n')\n"
        "vos.mkdir('/Python/lib/mypkg')\n"
        "vos.write('/Python/lib/mypkg/__init__.py', '')\n"
        "vos.write('/Python/lib/mypkg/greet.py', 'MSG = \"HI_PKG\"\\n')\n"
        "import helper_mod\n"
        "from mypkg.greet import MSG\n"
        "print(helper_mod.triple(14), MSG)\n",
        "<import_test>"
    ));
    ASSERT_TRUE(strstr(s_out, "42 HI_PKG") != NULL);

    /* Test newly enabled stdlib C modules: re, binascii, hashlib, heapq */
    clear_out();
    ASSERT_TRUE(vos_py_exec_file_str(
        "import re, binascii, hashlib, heapq\n"
        "m = re.search(r'(\\d+)', 'pico2350b')\n"
        "h = binascii.hexlify(hashlib.sha256(b'vos').digest()).decode()[:8]\n"
        "q = [5, 1, 3]; heapq.heapify(q)\n"
        "print(m.group(1), binascii.b2a_base64(b'ok').decode().strip(), len(h), heapq.heappop(q))\n",
        "<stdlib_test>"
    ));
    ASSERT_TRUE(strstr(s_out, "2350 b2s= 8 1") != NULL);

    vos_fs_unmount();
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
    (void)system(cmd);
}

static void test_infinite_loop_watchdog_interrupt(void) {
    clear_out();
    bool ok = vos_py_exec_file_str("while True:\n    pass\n", "<inf>");
    ASSERT_TRUE(!ok);
    ASSERT_TRUE(strstr(s_out, "KeyboardInterrupt") != NULL);
}

int main(void) {
    volatile int stack_top = 0;
    printf("Running V OS MicroPython embed tests...\n");
    vos_py_set_output(capture_out, NULL);
    if (!vos_py_init((void *)&stack_top)) {
        fprintf(stderr, "FATAL: vos_py_init failed\n");
        return 1;
    }

    RUN_TEST(test_repl_expr_math_json_and_fstrings);
    RUN_TEST(test_multiline_repl_detection_and_def);
    RUN_TEST(test_vos_module_fs_and_run_py_file);
    RUN_TEST(test_infinite_loop_watchdog_interrupt);

    printf("\nResult: %d/%d passed\n", s_run - s_fail, s_run);
    return (s_fail == 0) ? 0 : 1;
}
