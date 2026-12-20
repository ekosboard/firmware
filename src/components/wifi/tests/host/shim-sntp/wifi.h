#ifndef SHIM_SNTP_WIFI_H
#define SHIM_SNTP_WIFI_H
/* Host stand-in for components/wifi/include/wifi.h: what SNTP.c needs, with the same signatures. */
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
esp_err_t   init_sntp(void);
void        stop_sntp(void);
#endif
