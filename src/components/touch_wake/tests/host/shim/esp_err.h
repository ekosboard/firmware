/* Host stand-in for the part of esp_err.h that touch_wake_store.c uses. */
#ifndef SHIM_ESP_ERR_H
#define SHIM_ESP_ERR_H
typedef int esp_err_t;
#define ESP_OK                      0
#define ESP_FAIL                    (-1)
#define ESP_ERR_INVALID_ARG         0x102
#define ESP_ERR_INVALID_STATE       0x103
#define ESP_ERR_NVS_NOT_FOUND       0x1102
#define ESP_ERR_NVS_INVALID_LENGTH  0x110c
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE 0x1107
static inline const char *esp_err_to_name(esp_err_t e) { (void)e; return "ERR"; }
#endif
