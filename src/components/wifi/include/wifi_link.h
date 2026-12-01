#ifndef WIFI_LINK_H
#define WIFI_LINK_H

/* State of the Wi-Fi station as `GET /api/system/wifi/status` reports it (API 0.7.0).
 *
 * The state is fed by the Wi-Fi event handler (event.c), by the start of an attempt (STA_mode.c) and
 * by a watchdog; it is only a record: nothing here starts or stops the radio. The raw reason of the
 * last disconnection (wifi_err_reason_t of ESP-IDF) is kept next to the small stable enum the API
 * exposes. */

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* An attempt (the first connect and the automatic retries) that has not ended after this long is
 * declared failed: `timeout`, or `no_ip` when the link was up but DHCP gave nothing. */
#define WIFI_LINK_ATTEMPT_TIMEOUT_MS 40000

typedef enum {
    WIFI_LINK_IDLE = 0,     /* station stopped, or no attempt yet */
    WIFI_LINK_CONNECTING,   /* an attempt is running, retries included */
    WIFI_LINK_CONNECTED,    /* the station has an IP address */
    WIFI_LINK_FAILED        /* the last attempt ended without a link */
} wifi_link_state_t;

typedef enum {
    WIFI_LINK_REASON_NONE = 0,
    WIFI_LINK_REASON_WRONG_PASSWORD,
    WIFI_LINK_REASON_NETWORK_NOT_FOUND,
    WIFI_LINK_REASON_TIMEOUT,
    WIFI_LINK_REASON_NO_IP,
    WIFI_LINK_REASON_OTHER
} wifi_link_reason_t;

typedef struct {
    wifi_link_state_t   state;
    wifi_link_reason_t  reason;         /* only meaningful when state is FAILED */
    int                 reason_code;    /* raw code of the last disconnection event, 0 = none seen */
} wifi_link_info_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Creates the watchdog; called once by init_wifi_event_group(). */
    void                wifi_link_init(void);

    /* A connection attempt starts (state CONNECTING, watchdog armed, last reason forgotten). */
    void                wifi_link_attempt_begin(void);
    /* The station is associated with the access point (IP not obtained yet). */
    void                wifi_link_note_associated(void);
    /* A disconnection event with its raw reason. A CONNECTED station goes back to CONNECTING:
     * the event handler retries. */
    void                wifi_link_note_disconnect(int reason_code);
    /* The event handler gave up (retries exhausted): state FAILED. */
    void                wifi_link_attempt_failed(void);
    /* The station got an IP address. */
    void                wifi_link_connected(void);
    /* The Wi-Fi driver was stopped. */
    void                wifi_link_stopped(void);
    /* The attempt in progress is dropped on purpose (the setup access point opens): back to IDLE. */
    void                wifi_link_attempt_cancelled(void);

    /* The next end of attempt (IP obtained, or failure) comes from PUT /api/system/wifi/connect:
     * a success is then recorded in the stored network status, as wifi_start_sta() does; a failure is
     * not (see api_connect_done()). */
    void                wifi_link_api_connect_requested(void);
    /* The station is already connected to the saved network: same record as a success. */
    void                wifi_link_api_connect_already_connected(void);

    void                wifi_link_get(wifi_link_info_t *out);
    /* SSID joined, being joined or tried last (the driver's, else the saved one); "" if none. */
    void                wifi_link_get_ssid(char *buf, size_t len);

    wifi_link_reason_t  wifi_link_map_reason(int reason_code);
    const char          *wifi_link_state_str(wifi_link_state_t state);
    const char          *wifi_link_reason_str(wifi_link_reason_t reason);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
