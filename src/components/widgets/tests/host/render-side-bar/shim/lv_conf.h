/* LVGL 9.2.2 configuration of the host render of the side bar: the board's values that matter (8-bit colour, I1 display
 * in direct render mode, 1 bpp fonts, built-in allocator), everything else at its default. */
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 8
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (4 * 1024 * 1024)
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 0
#define LV_USE_ASSERT_MALLOC 0
#define LV_USE_ASSERT_STYLE 0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ 0
#define LV_DRAW_SW_SUPPORT_I1 1
#define LV_DRAW_SW_SUPPORT_L8 1
#define LV_DRAW_SW_COMPLEX 1
#define LV_USE_THEME_DEFAULT 1
#define LV_USE_THEME_SIMPLE 1
#endif
