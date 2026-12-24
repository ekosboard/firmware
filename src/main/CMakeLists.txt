idf_component_register(
    SRCS 
    "main.c"
    "board_reset.c"
    "battery_policy.c"
    "battery_cut.c"
    "sleep_wake.c"
    "wifi_cycle.c"
    "input_manager_task.c"
    "input_chord.c"
    "ota_screen_task.c"
    "config_dismiss.c"
    "chord_core.c"
    "widget_manager_task.c"
    "power_manager_task.c"
    "touch_window_run.c"
    "update_manager_task.c"
    "setup/setup_persistent_state.c"
    "setup/setup_spi_bus.c"
    "setup/setup_ui_tasks.c"
    "setup/state_manager.c"
    "setup/setup_timeout.c"
    "state_handler/state_init_handler.c"
    "state_handler/state_config_handler.c"
    "state_handler/state_idle_handler.c"

    INCLUDE_DIRS 
    "include"

    REQUIRES
    filesystem_interface
    wifi
    HTTP_server
    HTTPS_request
    EPD
    UI
    driver
    touch_gt911
    screen_manager
    data_providers
    screen_scheduler
    i2c_manager
    spi_manager
    sd_card
    clock_source
    touch_wake
)

#littlefs_create_partition_image(littlefs ../littlefs FLASH_IN_PROJECT)
#idf.py littlefs-flash
littlefs_create_partition_image(littlefs ../littlefs)
