#ifndef SHIM_SNTP_ESP_NETIF_SNTP_H
#define SHIM_SNTP_ESP_NETIF_SNTP_H
/* The fields of esp_sntp_config_t that SNTP.c touches, with the defaults of ESP_NETIF_SNTP_DEFAULT_CONFIG (IDF 6.0.1):
 * wait_for_sync is TRUE there, which is why SNTP.c sets it false. */
#include <stdbool.h>
#include <sys/time.h>
#include "esp_err.h"
typedef void (*esp_sntp_time_cb_t)(struct timeval *tv);
typedef struct { bool start; bool wait_for_sync; esp_sntp_time_cb_t sync_cb; const char *server; } esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server_name) { .start = true, .wait_for_sync = true, .sync_cb = NULL, .server = server_name }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config);
void esp_netif_sntp_deinit(void);
#endif
