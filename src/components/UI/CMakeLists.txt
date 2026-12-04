# System screens (design spec 2026-11-09) and their drawing helpers. Nothing calls them
# yet, so they are only compiled when CONFIG_EKOS_UI_PREVIEW is set (Kconfig: EKOS -- UI).
set(system_screens_srcs)
# if(CONFIG_EKOS_UI_PREVIEW)
    list(APPEND system_screens_srcs
        "draw/draw_common.c"
        "draw/screen/system/splash.c"
        "draw/screen/system/get_app.c"
        "draw/screen/system/wifi_pairing.c"
        "draw/screen/system/wifi_connected.c"
        "draw/screen/system/ready.c"
        "draw/screen/system/battery_low.c"
        "draw/screen/system/battery_empty.c"
        "draw/screen/system/wifi_failed.c"
        "draw/screen/system/reset_confirm.c")
# endif()

idf_component_register(
    SRCS 
    "UI.c"
    "init_lvgl.c"
    "lvgl_tick.c"
    "draw/qrcode.c"
    "draw/btn_bottom_left.c"
    "draw/btn_bottom_right.c"
    "draw/screen/wifi_config.c"
    "draw/screen/wifi_pairing.c"
    "draw/screen/wifi_success.c"
    "draw/screen/wifi_failed.c"
    "draw/screen/reset_confirm.c"
    "draw/screen/battery.c"
    "draw/screen/splash_screen.c"
    "font/font_C/roboto_bold_14.c"
    "font/font_C/roboto_bold_16.c"
    "font/font_C/roboto_bold_18.c"
    "font/font_C/roboto_bold_22.c"
    "font/font_C/roboto_bold_24.c"
    "font/font_C/roboto_bold_28.c"
    "font/font_C/roboto_bold_32.c"
    "font/font_C/roboto_bold_48.c"
    "font/font_C/roboto_bold_64.c"
    "font/font_C/roboto_bold_96.c"
    "font/font_C/roboto_bold_128.c"
    "font/font_C/roboto_reg_14.c"
    "font/font_C/roboto_reg_16.c"
    "font/font_C/roboto_reg_18.c"
    "font/font_C/roboto_reg_22.c"
    "font/font_C/roboto_reg_24.c"
    "font/font_C/roboto_reg_28.c"
    "font/font_C/roboto_reg_32.c"
    "font/font_C/roboto_reg_48.c"
    "font/font_C/roboto_reg_64.c"
    "font/font_C/roboto_reg_96.c"
    "font/font_C/roboto_reg_128.c"
    "font/font_icons/symbol_nerdfont_16.c"
    "font/font_icons/symbol_nerdfont_18.c"
    "font/font_icons/symbol_nerdfont_22.c"
    "font/font_icons/symbol_nerdfont_24.c"
    "font/font_icons/symbol_nerdfont_28.c"
    "font/font_icons/symbol_nerdfont_32.c"
    "font/font_icons/symbol_nerdfont_48.c"
    "font/font_icons/symbol_nerdfont_64.c"
    "font/font_icons/symbol_nerdfont_96.c"
    "font/font_icons/symbol_nerdfont_128.c"
    "lvgl_utils/screen_manager.c"
    "img/logo_ekos.c"
    ${system_screens_srcs}

    INCLUDE_DIRS 
    "include"

    REQUIRES
    lvgl
    EPD
    touch_gt911
    filesystem_interface
    HTTPS_request
    wifi
    widgets
)
