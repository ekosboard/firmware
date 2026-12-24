#include "main.h"
#include "board_reset.h"
#include "clock_source.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_system.h"
#include "filesystem_interface.h"
#include "ota_validation.h"
#include "freertos/idf_additions.h"
#include "portmacro.h"
#include "screen_scheduler_task.h"
#include "state_manager.h"
#include "time_format_store.h"
#include "timezone_config.h"
#include "wake_coordinator.h"
#include <stdbool.h>


static TaskHandle_t setup_task_handle[SETUP_TASK_COUNT];

void app_main(void)
{
    /* Why the chip started: 1 power-on, 3 software, 4 panic, 5 deep sleep, 6 interrupt watchdog, 7 task watchdog,
     * 8 other watchdog, 9 brownout (esp_reset_reason_t). A crash then reads 'Guru Meditation' ... 'rst:0xc' above it. */
    ESP_LOGW("APP_MAIN", "reset reason %d", (int)esp_reset_reason());

    /* Arms the rollback guard first: it covers everything that follows. */
    ota_validation_init();

    /* The lock of the clock and where its time comes from (fw#68). The line says what a restart kept: the time survives a
     * software restart or an update, not a power cut. */
    clock_source_init();
    clock_source_log("boot");

    /* LittleFS is mounted once, here, before any task can use it: the screen scheduler loads its
     * schedule as soon as it starts. setup_persistent_state() calls mount_lfs() again, which then
     * does nothing. */
    if (mount_lfs() != ESP_OK)
        ESP_LOGE("APP_MAIN", "LittleFS mount failed");

    /* A reset the user confirmed with the two-button gesture and that a power cut interrupted is finished here, before
     * any task exists: the screen scheduler reads its schedule from LittleFS as soon as it starts. */
    board_reset_resume_pending();

    /* The timezone of the user (default Europe/Paris) is in force from here on, before any task reads the local
     * time. After the reset above, so that a factory reset gives the default. */
    timezone_config_apply();
    timezone_config_set_changed_cb(widget_manager_timezone_changed);

    /* The time the app gives (POST /api/system/config/time, fw#68): the widgets that show the time of day are redrawn. */
    clock_source_set_changed_cb(widget_manager_clock_changed);

    /* The way the board writes a time of day (24 h or 12 h), in force from here on: every widget reads it when it draws. */
    time_format_store_load();
    time_format_store_set_changed_cb(widget_manager_time_format_changed);

    /* 8 KB: the power manager draws the battery screens (LVGL objects) as well as it sleeps */
    xTaskCreate(power_manager_task,
            "power_manager_task",
            8192,
            &setup_task_handle,
            3,
            &setup_task_handle[POWER_MANAGER_TASK]);

    xTaskCreate(update_manager_task,
            "update_manager_task",
            (4096 * 2),
            &setup_task_handle[POWER_MANAGER_TASK],
            3,
            &setup_task_handle[UPDATE_MANAGER_TASK]);

    xTaskCreate(setup_ui_tasks,
            "setup_ui",
            4096,
            NULL,
            2,
            &setup_task_handle[SETUP_UI_TASK]);

    xTaskCreate(setup_timeout_task,
            "setup_timeout",
            4096,
            NULL,
            2,
            &setup_task_handle[SETUP_TIMEOUT_TASK]);

    xTaskCreate(screen_scheduler_task,
            "screen_scheduler",
            4096,
            &setup_task_handle[UPDATE_MANAGER_TASK],
            3,
            &setup_task_handle[SCREEN_SCHEDULER_TASK]);

    wake_coordinator_init(&setup_task_handle[POWER_MANAGER_TASK]);
    state_manager_init(setup_task_handle);
    esp_event_post_to(state_manager_loop,
            INIT_EVENT,
            INIT_BEGIN,
            NULL,
            0,
            portMAX_DELAY);

}
