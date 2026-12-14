/* LVGL 9.2.2 as the firmware has it where it matters for test_widget_frame.c: 8-bit colour, the default theme (the
 * boxes the old widgets make with lv_obj_create() get its padding), flex, software drawing into an I1 display. Everything
 * else at its default. The pool is large: nothing here is about memory. */
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 8
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (2 * 1024 * 1024)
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
#define LV_USE_THEME_DEFAULT 1
#define LV_USE_THEME_SIMPLE 1
#endif
