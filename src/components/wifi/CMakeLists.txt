idf_component_register(
    SRCS 
    "wifi.c"
    "mDNS.c"
    "STA_mode.c"
    "AP_mode.c"
    "ap_identity.c"
    "ap_password.c"
    "event.c"
    "wifi_link.c"
    "wifi_rejoin.c"
    "wifi_rejoin_policy.c"
    "SNTP.c"
    "scan.c"
    "wifi_switch_task.c"
    "queue/wifi_switch_queue.c"

    INCLUDE_DIRS 
    "include"

    REQUIRES
    esp_wifi
    esp_timer
    nvs_flash
    mdns
    filesystem_interface
    UI
)
