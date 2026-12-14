idf_component_register(
    SRCS 
    "filesystem_interface.c"
    "fs_json_utils.c"
    "nvs/nvs_init.c"
    "nvs/nvs_wifi.c"
    "nvs/nvs_ap.c"
    "nvs/nvs_reset.c"
    "nvs/nvs_setup_state.c"
    "nvs/nvs_device_info.c"
    "nvs/nvs_auth.c"
    "nvs/nvs_timezone.c"
    "timezone_posix.c"
    "lfs/lfs_init.c"
    "lfs/lfs_utils.c"
    "lfs/lfs_reset.c"

    INCLUDE_DIRS 
    "include"

    REQUIRES
    nvs_flash
    vfs
    esp_timer
    littlefs
    cjson
)
