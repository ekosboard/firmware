#ifndef FILESYSTEM_INTERFACE_H
#define FILESYSTEM_INTERFACE_H

#include "cJSON.h"
#include "esp_err.h"
#include "nvs_flash.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SETUP_MAGIC_KEY 0xCAFEBABE
#define WIDGET_TEMPLATE_INDEX "widget_template_list.json"
#define LFS_BASE_PATH       "/littlefs"
#define LFS_TEMPLATE_DIR    "template"
#define LFS_INSTANCE_DIR    "instance"
#define MAX_PATH_LEN        128

typedef struct setup_state_s {
    int32_t magic_key;
    int8_t  setup_status;
    int8_t  network_status;
    int8_t  screen_id;
    int64_t timestamp;
    char    timezone[64];
} setup_state_t;

#ifdef __cplusplus
extern "C" {
#endif

    ////////////////////////////////////////////////////////////////////////////////
    //  NVS
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t   nvs_init_interface(void);
    esp_err_t   nvs_wifi_write_credential(char *ssid, char *password);
    esp_err_t   nvs_wifi_read_credential(char *ssid_buf, size_t ssid_buf_size, char *password_buf, size_t password_buf_size);
    /* Password of the setup access point of the board (own namespace, see nvs/nvs_ap.c) */
    esp_err_t   nvs_ap_write_password(const char *password);
    esp_err_t   nvs_ap_read_password(char *buf, size_t buf_size);
    esp_err_t   nvs_setup_state_write_magic_key();
    esp_err_t   nvs_setup_state_read_all(setup_state_t *setup_state);
    esp_err_t   nvs_setup_state_write_all(setup_state_t *setup_state);
    esp_err_t   nvs_setup_state_write_setup_status(int8_t setup_status);
    esp_err_t   nvs_setup_state_write_network_status(int8_t network_status);
    esp_err_t   nvs_setup_state_write_screen_id(int8_t screen_id);
    esp_err_t   nvs_setup_state_write_timestamp(int64_t timestamp);
    esp_err_t   nvs_setup_state_write_timezone(char *timezone);
    int8_t      nvs_setup_state_read_setup_status();
    int8_t      nvs_setup_state_read_network_status();
    int8_t      nvs_setup_state_read_screen_id();
    int64_t     nvs_setup_state_read_timestamp();
    esp_err_t   nvs_setup_state_read_timezone(char *timezone);

    ////////////////////////////////////////////////////////////////////////////////
    //  LFS
    //  Internal flash storage (widget lists, instances, templates, schedule). LittleFS is
    //  mounted once at boot, by setup_persistent_state(), and stays mounted: do not call
    //  mount_lfs()/unmount_lfs() around file accesses. All paths start with LFS_BASE_PATH.
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t   mount_lfs(void);
    esp_err_t   unmount_lfs(void);
    esp_err_t   list_files_lfs(void);
    esp_err_t   lfs_get_template_path(const char *filename, char *out_path, size_t out_size);
    esp_err_t   lfs_get_instance_path(const char *filename, char *out_path, size_t out_size);
    esp_err_t   check_file_lfs(const char *path);
    esp_err_t   write_file_lfs(const char *path, char *data);

    ////////////////////////////////////////////////////////////////////////////////
    //  JSON UTILS
    ////////////////////////////////////////////////////////////////////////////////
    cJSON       *read_json_file(const char *path);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
