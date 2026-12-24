#ifndef SHIM_ESP_ERR_H
#define SHIM_ESP_ERR_H
/* Host stand-in for the part of ESP-IDF that wifi_rejoin.c and wifi_link.h use (tests/host/test_wifi_rejoin_glue.c). */
typedef int esp_err_t;
#define ESP_OK                  0
#define ESP_FAIL                (-1)
#define ESP_ERR_WIFI_BASE       0x3001
#define ESP_ERR_WIFI_CONN       (ESP_ERR_WIFI_BASE + 3)
#define ESP_ERR_WIFI_NOT_CONNECT (ESP_ERR_WIFI_BASE + 10)
#endif
