#include "core/vos_sheet.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int s_run = 0;
static int s_fail = 0;

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        s_fail++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_INT(e, a) do { \
    long long _e = (long long)(e), _a = (long long)(a); \
    if (_e != _a) { \
        fprintf(stderr, "  FAIL %s:%d: expected %lld, got %lld (%s)\n", __FILE__, __LINE__, _e, _a, #a); \
        s_fail++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_DBL(e, a) do { \
    double _e = (double)(e), _a = (double)(a); \
    if (fabs(_e - _a) > 1e-6) { \
        fprintf(stderr, "  FAIL %s:%d: expected %.6f, got %.6f (%s)\n", __FILE__, __LINE__, _e, _a, #a); \
        s_fail++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_STR(e, a) do { \
    if (strcmp((e), (a)) != 0) { \
        fprintf(stderr, "  FAIL %s:%d: expected \"%s\", got \"%s\"\n", __FILE__, __LINE__, (e), (a)); \
        s_fail++; \
        return; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int _b = s_fail; \
    s_run++; \
    fn(); \
    if (s_fail == _b) printf("  PASS %s\n", #fn); \
} while (0)

static void test_numbers_text_and_formula_arithmetic(void) {
    vos_sheet_t sh;
    vos_sheet_init(&sh);

    ASSERT_TRUE(vos_sheet_set_cell(&sh, 0, 0, "Title"));
    ASSERT_TRUE(vos_sheet_set_cell(&sh, 1, 0, "10"));
    ASSERT_TRUE(vos_sheet_set_cell(&sh, 2, 0, "2.5"));
    ASSERT_TRUE(vos_sheet_set_cell(&sh, 3, 0, "=(B1 + 2) * c1 - 5"));

    const vos_cell_t *c0 = vos_sheet_get_cell(&sh, 0, 0);
    const vos_cell_t *c3 = vos_sheet_get_cell(&sh, 3, 0);
    ASSERT_EQ_INT(VOS_CELL_TEXT, c0->kind);
    ASSERT_EQ_STR("Title", c0->display);

    ASSERT_EQ_INT(VOS_CELL_NUM, c3->kind);
    ASSERT_EQ_DBL(25.0, c3->value);
    ASSERT_EQ_STR("25", c3->display);

    /* Updating dependency recalculates formula automatically */
    ASSERT_TRUE(vos_sheet_set_cell(&sh, 1, 0, "18"));
    ASSERT_EQ_DBL(45.0, vos_sheet_get_cell(&sh, 3, 0)->value);
}

static void test_range_functions_sum_avg_min_max_count(void) {
    vos_sheet_t sh;
    vos_sheet_init(&sh);

    vos_sheet_set_cell(&sh, 0, 0, "Header"); /* text ignored in range */
    vos_sheet_set_cell(&sh, 0, 1, "10");
    vos_sheet_set_cell(&sh, 0, 2, "20");
    vos_sheet_set_cell(&sh, 0, 3, "30");
    vos_sheet_set_cell(&sh, 1, 1, "40");

    vos_sheet_set_cell(&sh, 2, 0, "=SUM(A1:A4, B2)");
    vos_sheet_set_cell(&sh, 2, 1, "=AVG(A1:A4)");
    vos_sheet_set_cell(&sh, 2, 2, "=MIN(A2:B2)");
    vos_sheet_set_cell(&sh, 2, 3, "=MAX(A2:B4)");
    vos_sheet_set_cell(&sh, 2, 4, "=COUNT(A1:B4)");

    ASSERT_EQ_DBL(100.0, vos_sheet_get_cell(&sh, 2, 0)->value);
    ASSERT_EQ_DBL(20.0,  vos_sheet_get_cell(&sh, 2, 1)->value);
    ASSERT_EQ_DBL(10.0,  vos_sheet_get_cell(&sh, 2, 2)->value);
    ASSERT_EQ_DBL(40.0,  vos_sheet_get_cell(&sh, 2, 3)->value);
    ASSERT_EQ_DBL(4.0,   vos_sheet_get_cell(&sh, 2, 4)->value);
}

static void test_errors_div0_cycle_ref_syntax(void) {
    vos_sheet_t sh;
    vos_sheet_init(&sh);

    vos_sheet_set_cell(&sh, 0, 0, "=10/0");
    ASSERT_EQ_INT(VOS_CELL_ERR, vos_sheet_get_cell(&sh, 0, 0)->kind);
    ASSERT_EQ_STR("#DIV0!", vos_sheet_get_cell(&sh, 0, 0)->display);

    /* Mutual cycle A2 <-> B2 */
    vos_sheet_set_cell(&sh, 0, 1, "=B2+1");
    vos_sheet_set_cell(&sh, 1, 1, "=A2+1");
    ASSERT_EQ_INT(VOS_CELL_ERR, vos_sheet_get_cell(&sh, 0, 1)->kind);
    ASSERT_EQ_STR("#CYCLE!", vos_sheet_get_cell(&sh, 0, 1)->display);

    /* Out-of-bounds ref (column Z) */
    vos_sheet_set_cell(&sh, 0, 2, "=Z99+1");
    ASSERT_EQ_INT(VOS_CELL_ERR, vos_sheet_get_cell(&sh, 0, 2)->kind);
    ASSERT_EQ_STR("#REF!", vos_sheet_get_cell(&sh, 0, 2)->display);

    /* Syntax error */
    vos_sheet_set_cell(&sh, 0, 3, "=1+*2");
    ASSERT_EQ_INT(VOS_CELL_ERR, vos_sheet_get_cell(&sh, 0, 3)->kind);
    ASSERT_EQ_STR("#ERR!", vos_sheet_get_cell(&sh, 0, 3)->display);
}

static void test_demo_and_sh_file_roundtrip(void) {
    char tmp_root[128];
    snprintf(tmp_root, sizeof(tmp_root), "/tmp/vos_sheet_test_%d", (int)getpid());
    char cmd[200];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", tmp_root);
    int rc = system(cmd);
    ASSERT_EQ_INT(0, rc);

    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_init(tmp_root));
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_mount());
    ASSERT_EQ_INT(VOS_FS_OK, vos_fs_ensure_layout());

    vos_sheet_t sh;
    vos_sheet_load_demo(&sh);
    /* Demo totals: 75 + 14 + 13 = 102, avg = 34 */
    ASSERT_EQ_DBL(102.0, vos_sheet_get_cell(&sh, 3, 5)->value);
    ASSERT_EQ_DBL(34.0,  vos_sheet_get_cell(&sh, 3, 6)->value);

    ASSERT_EQ_INT(VOS_FS_OK, vos_sheet_save(&sh, "/Sheets/budget.sh"));

    vos_sheet_t loaded;
    vos_sheet_init(&loaded);
    ASSERT_EQ_INT(VOS_FS_OK, vos_sheet_load(&loaded, "/Sheets/budget.sh"));
    ASSERT_EQ_STR("=SUM(D2:D4)", vos_sheet_get_cell(&loaded, 3, 5)->raw);
    ASSERT_EQ_DBL(102.0, vos_sheet_get_cell(&loaded, 3, 5)->value);
    ASSERT_EQ_DBL(34.0,  vos_sheet_get_cell(&loaded, 3, 6)->value);

    vos_fs_unmount();
    rc = system(cmd);
    (void)rc;
}

int main(void) {
    printf("Running V OS Spreadsheet (.sh) tests...\n");
    RUN_TEST(test_numbers_text_and_formula_arithmetic);
    RUN_TEST(test_range_functions_sum_avg_min_max_count);
    RUN_TEST(test_errors_div0_cycle_ref_syntax);
    RUN_TEST(test_demo_and_sh_file_roundtrip);

    printf("\nResult: %d/%d passed\n", s_run - s_fail, s_run);
    return (s_fail == 0) ? 0 : 1;
}
