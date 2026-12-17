#include "vscript/vscript.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static uint8_t s_arena[2 * 1024 * 1024];
static uint32_t s_fake_ms = 1000;

static uint32_t fake_clock(void) {
    return s_fake_ms;
}

static vscript_vm_t *new_vm(void) {
    s_fake_ms = 1000;
    return vscript_create(s_arena, sizeof(s_arena), fake_clock);
}

static void run_until_idle(vscript_vm_t *vm, int max_ticks) {
    for (int i = 0; i < max_ticks; i++) {
        vscript_status_t st = vscript_step(vm, 256);
        if (st == VS_STATUS_WAITING || st == VS_STATUS_FINISHED ||
            st == VS_STATUS_STOPPED || st == VS_STATUS_ERROR) {
            return;
        }
    }
}

static void test_precedence_and_not_below_cmp(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "var x = 3\n"
        "var a = 2 + 3 * 4\n"
        "var b = not x = 4\n"
        "var c = not x = 3\n"
        "var d = not false and true\n"
        "var e = \"Count: \" + a\n";

    ASSERT_TRUE(vscript_load(vm, src, "test"));
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(VS_STATUS_FINISHED, vscript_status(vm));

    double v = 0;
    const char *s = NULL;
    ASSERT_TRUE(vscript_get_global_num(vm, "a", &v)); ASSERT_EQ_DBL(14.0, v);
    ASSERT_TRUE(vscript_get_global_num(vm, "b", &v)); ASSERT_EQ_DBL(1.0, v);
    ASSERT_TRUE(vscript_get_global_num(vm, "c", &v)); ASSERT_EQ_DBL(0.0, v);
    ASSERT_TRUE(vscript_get_global_num(vm, "d", &v)); ASSERT_EQ_DBL(1.0, v);
    ASSERT_TRUE(vscript_get_global_str(vm, "e", &s)); ASSERT_EQ_STR("Count: 14", s);
}

static void test_hoisted_recursion_and_loops(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "var f5 = fact(5)\n"
        "var sum = 0\n"
        "for i = 1 to 10\n"
        "  if i = 5\n"
        "    continue\n"
        "  elif i = 9\n"
        "    break\n"
        "  end\n"
        "  sum = sum + i\n"
        "end\n"
        "var down = 0\n"
        "for k = 6 to 0 step -2\n"
        "  down = down + k\n"
        "end\n"
        "func fact(n)\n"
        "  if n <= 1\n"
        "    return 1\n"
        "  else\n"
        "    return n * fact(n - 1)\n"
        "  end\n"
        "end\n";

    ASSERT_TRUE(vscript_load(vm, src, "loops"));
    run_until_idle(vm, 50);
    ASSERT_EQ_INT(VS_STATUS_FINISHED, vscript_status(vm));

    double v = 0;
    ASSERT_TRUE(vscript_get_global_num(vm, "f5", &v));   ASSERT_EQ_DBL(120.0, v);
    /* 1+2+3+4+6+7+8 = 31 */
    ASSERT_TRUE(vscript_get_global_num(vm, "sum", &v));  ASSERT_EQ_DBL(31.0, v);
    /* 6+4+2+0 = 12 */
    ASSERT_TRUE(vscript_get_global_num(vm, "down", &v)); ASSERT_EQ_DBL(12.0, v);
}

static void test_builtins_math_and_text_1based(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "var r1 = round(3.5)\n"
        "var r2 = round(-3.5)\n"
        "var t1 = mid(\"Hello World\", 7, 5)\n"
        "var t2 = upper(t1)\n"
        "var idx = find(\"VScript\", \"Scr\")\n"
        "var n = num(\"0x10\") + asc(\"A\")\n"
        "var ch = chr(66)\n"
        "print \"Hi\", r1, t2\n";

    ASSERT_TRUE(vscript_load(vm, src, "bi"));
    run_until_idle(vm, 30);
    ASSERT_EQ_INT(VS_STATUS_FINISHED, vscript_status(vm));

    double v = 0;
    const char *s = NULL;
    ASSERT_TRUE(vscript_get_global_num(vm, "r1", &v));  ASSERT_EQ_DBL(4.0, v);
    ASSERT_TRUE(vscript_get_global_num(vm, "r2", &v));  ASSERT_EQ_DBL(-4.0, v);
    ASSERT_TRUE(vscript_get_global_str(vm, "t1", &s));  ASSERT_EQ_STR("World", s);
    ASSERT_TRUE(vscript_get_global_str(vm, "t2", &s));  ASSERT_EQ_STR("WORLD", s);
    ASSERT_TRUE(vscript_get_global_num(vm, "idx", &v)); ASSERT_EQ_DBL(2.0, v);
    ASSERT_TRUE(vscript_get_global_num(vm, "n", &v));   ASSERT_EQ_DBL(81.0, v);
    ASSERT_TRUE(vscript_get_global_str(vm, "ch", &s));  ASSERT_EQ_STR("B", s);

    bool con_on = false;
    const char *con = vscript_console(vm, &con_on);
    ASSERT_TRUE(con_on);
    ASSERT_EQ_STR("Hi 4 WORLD\n", con);
}

static void test_counter_example_widgets_and_click(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "app \"Counter\"\n"
        "window 240, 160\n"
        "var n = 0\n"
        "label info at 20, 20 text \"Count: 0\"\n"
        "button plus at 20, 80 size 140, 50 text \"+1\"\n"
        "on click plus\n"
        "  n = n + 1\n"
        "  info.text = \"Count: \" + n\n"
        "end\n";

    ASSERT_TRUE(vscript_load(vm, src, "counter"));
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(VS_STATUS_WAITING, vscript_status(vm));
    ASSERT_EQ_STR("Counter", vscript_title(vm));
    ASSERT_EQ_INT(2, vscript_widget_count(vm));

    /* Click button via mouse coords inside [20..160, 80..130] */
    vscript_push_mouse(vm, VS_MOUSE_DOWN, 50, 100, true);
    vscript_push_mouse(vm, VS_MOUSE_UP, 50, 100, false);
    run_until_idle(vm, 20);
    ASSERT_EQ_STR("Count: 1", vscript_widget_get(vm, 0)->text);

    /* Click button directly via keyboard-focus widget helper */
    ASSERT_TRUE(vscript_click_widget(vm, 1));
    run_until_idle(vm, 20);
    ASSERT_EQ_STR("Count: 2", vscript_widget_get(vm, 0)->text);
}

static void test_bounce_example_timer_and_box(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "app \"Bounce\"\n"
        "window 200, 120\n"
        "var bx = 10\n"
        "var vx = 15\n"
        "box ball at 10, 40 size 20, 20 bg 0xFF4040\n"
        "on timer 20\n"
        "  bx = bx + vx\n"
        "  if bx > 180\n"
        "    vx = -vx\n"
        "  end\n"
        "  ball.x = bx\n"
        "end\n";

    ASSERT_TRUE(vscript_load(vm, src, "bounce"));
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(VS_STATUS_WAITING, vscript_status(vm));
    ASSERT_EQ_INT(10, vscript_widget_get(vm, 0)->x);

    /* Advance 20 ms -> timer fires once */
    s_fake_ms += 20;
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(25, vscript_widget_get(vm, 0)->x);

    /* Advance 100 ms (overdue) -> non-catching-up: fires ONCE, resets next due to now+20 */
    s_fake_ms += 100;
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(40, vscript_widget_get(vm, 0)->x);
    run_until_idle(vm, 10);
    ASSERT_EQ_INT(40, vscript_widget_get(vm, 0)->x);
}

static void test_canvas_rgb565_drawing_and_mouse_draw(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "app \"Draw\"\n"
        "window 240, 200\n"
        "canvas c at 10, 10 size 100, 80 color 0xFF0000 bg 0xFFFFFF\n"
        "fillrect(c, 5, 5, 10, 10, rgb(0, 255, 0))\n"
        "var p_in = getpixel(c, 7, 7)\n"
        "var p_out = getpixel(c, -1, 0)\n"
        "on mouse down\n"
        "  fillcircle(c, mousex(c), mousey(c), 3, 0x0000FF)\n"
        "end\n";

    ASSERT_TRUE(vscript_load(vm, src, "draw"));
    run_until_idle(vm, 40);
    ASSERT_EQ_INT(VS_STATUS_WAITING, vscript_status(vm));
    ASSERT_TRUE(vscript_uses_pointer(vm));

    double p_in = 0, p_out = 0;
    ASSERT_TRUE(vscript_get_global_num(vm, "p_in", &p_in));
    ASSERT_TRUE(vscript_get_global_num(vm, "p_out", &p_out));
    ASSERT_EQ_INT(0x00FF00, (int)p_in);
    ASSERT_EQ_INT(-1, (int)p_out);

    /* Click at window (40, 35) -> canvas local (30, 25) */
    vscript_push_mouse(vm, VS_MOUSE_DOWN, 40, 35, true);
    run_until_idle(vm, 40);

    const vscript_widget_t *cw = vscript_widget_get(vm, 0);
    ASSERT_TRUE(cw && cw->pixels != NULL);
    uint16_t px = cw->pixels[25 * cw->w + 30];
    ASSERT_EQ_INT((int)vscript_rgb888_to_565(0x0000FFu), (int)px);
}

static void test_infinite_loop_yield_and_stop(void) {
    vscript_vm_t *vm = new_vm();
    const char *src =
        "var i = 0\n"
        "while true\n"
        "  i = i + 1\n"
        "end\n";

    ASSERT_TRUE(vscript_load(vm, src, "hang"));
    ASSERT_EQ_INT(VS_STATUS_RUNNING, vscript_step(vm, 256));

    double i_val = 0;
    ASSERT_TRUE(vscript_get_global_num(vm, "i", &i_val));
    ASSERT_TRUE(i_val > 10.0);

    /* Safe abort halts immediately */
    vscript_stop(vm);
    ASSERT_EQ_INT(VS_STATUS_STOPPED, vscript_step(vm, 256));
}

static void test_runtime_errors_match_spec(void) {
    vscript_vm_t *vm = new_vm();

    /* Canvas resize error */
    const char *src1 =
        "canvas c at 0, 0 size 20, 20\n"
        "c.w = 50\n";
    ASSERT_TRUE(vscript_load(vm, src1, "err1"));
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(VS_STATUS_ERROR, vscript_status(vm));
    ASSERT_EQ_STR("a canvas keeps its size", vscript_error_msg(vm));

    /* Division by zero */
    const char *src2 = "var x = 10 / 0\n";
    ASSERT_TRUE(vscript_load(vm, src2, "err2"));
    run_until_idle(vm, 20);
    ASSERT_EQ_INT(VS_STATUS_ERROR, vscript_status(vm));
    ASSERT_EQ_STR("division by zero", vscript_error_msg(vm));
}

int main(void) {
    printf("Running VScript VM & Volos .vs compatibility tests...\n");
    RUN_TEST(test_precedence_and_not_below_cmp);
    RUN_TEST(test_hoisted_recursion_and_loops);
    RUN_TEST(test_builtins_math_and_text_1based);
    RUN_TEST(test_counter_example_widgets_and_click);
    RUN_TEST(test_bounce_example_timer_and_box);
    RUN_TEST(test_canvas_rgb565_drawing_and_mouse_draw);
    RUN_TEST(test_infinite_loop_yield_and_stop);
    RUN_TEST(test_runtime_errors_match_spec);

    printf("\nResult: %d/%d passed\n", s_run - s_fail, s_run);
    return (s_fail == 0) ? 0 : 1;
}
