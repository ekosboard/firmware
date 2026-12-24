#ifndef SHIM_SNTP_ESP_ERR_H
#define SHIM_SNTP_ESP_ERR_H
/* Host stand-in for the part of ESP-IDF that SNTP.c uses (tests/host/test_sntp_glue.c). */
typedef int esp_err_t;
#define ESP_OK                  0
#define ESP_FAIL                (-1)
#define ESP_ERR_INVALID_STATE   0x103
static inline const char *esp_err_to_name(esp_err_t e) { return e == ESP_OK ? "ESP_OK" : "ERR"; }
#endif
