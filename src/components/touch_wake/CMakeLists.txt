# Wake the board by a touch on the screen during chosen hours (API 0.11.0, /api/system/config/touch-wake).
# The rule (hours, days, the decision) is pure C (touch_wake_core.c, tested on the host: tests/host/run.sh); the NVS side is
# touch_wake_store.c, and touch_wake_env.c is the one place the rest of the firmware tells what the board can do right now. Lot 2 (the
# wake-up itself, CONFIG_EKOS_TOUCH_WAKE): touch_wake_sleep.c is its rules (pure C, host test), touch_wake_power.c what the power manager calls.
# Lot 3: touch_window.c is the rule of the touch window (the delays, the cap, what it offers; pure C, host test), main/touch_window_run.c runs it.
idf_component_register(
    SRCS
    "touch_wake_core.c"
    "touch_wake_store.c"
    "touch_wake_env.c"
    "touch_wake_sleep.c"
    "touch_window.c"
    "touch_wake_power.c"

    INCLUDE_DIRS
    "include"

    REQUIRES
    nvs_flash
    esp_timer
    clock_source
    data_providers
    touch_gt911
)
