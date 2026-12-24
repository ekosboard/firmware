#ifndef SHIM_WIFI_H
#define SHIM_WIFI_H
/* Host stand-in for components/wifi/include/wifi.h: only what wifi_rejoin.c uses, with the same signatures. The
 * real header is checked by the build of the firmware; the link types come from the real wifi_link.h. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "esp_err.h"
#include "wifi_link.h"

#define ESP_LOGI(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGW(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGE(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
static inline const char *esp_err_to_name(esp_err_t e) { (void)e; return "ERR"; }

#define WIFI_STA_CONNECTED_BIT  (1u << 0)
#define WIFI_STA_FAIL_BIT       (1u << 1)
#define WIFI_STA_MAX_RETRY      5

typedef struct { int unused; } wifi_ap_record_t;
typedef struct { int unused; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED { 0 }
#define taskENTER_CRITICAL(m) do { (void)(m); } while (0)
#define taskEXIT_CRITICAL(m)  do { (void)(m); } while (0)

typedef unsigned EventBits_t;
typedef void *EventGroupHandle_t;
extern EventGroupHandle_t s_wifi_event_group;
EventBits_t xEventGroupClearBits(EventGroupHandle_t g, EventBits_t bits);
EventBits_t xEventGroupSetBits(EventGroupHandle_t g, EventBits_t bits);

esp_err_t   esp_wifi_connect(void);
esp_err_t   esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap);
bool        wifi_sta_is_started(void);
bool        wifi_ap_is_open(void);
bool        wifi_event_sta_is_held(void);
void        wifi_event_single_attempt(void);
bool        check_wifi_is_switching(void);

void        wifi_rejoin_setup(void);
void        wifi_rejoin_config_window(bool open);
void        wifi_rejoin_note_failed(void);
void        wifi_rejoin_note_connected(void);
void        wifi_rejoin_driver_stopped(void);
#endif
