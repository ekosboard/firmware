#ifndef WIFI_AP_H
#define WIFI_AP_H

#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_event_base.h"
#include "esp_wifi.h"
#include "esp_wifi_types_generic.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "lwip/err.h"
#include "lwip/sys.h"

#include "UI.h"
#include "filesystem_interface.h"
#include "wifi_link.h"
#include "ap_identity.h"


/* The SSID and the password of the setup access point are per board (ap_identity.h): no constant here. */
#define WIFI_AP_CHANNEL             1
#define WIFI_AP_MAX_STA_CONN        4

#define WIFI_STA_SSID_MAX_LEN       33
#define WIFI_STA_PWD_MAX_LEN        100
#define WIFI_STA_CONNECTED_BIT      BIT0
#define WIFI_STA_FAIL_BIT           BIT1
#define WIFI_STA_MAX_RETRY          5

#define MDNS_HOSTNAME               "ekos"
#define MDNS_INSTANCE               "EKOS Web Server"

#define STA_CONNECTED               0
#define STA_DISCONNECTED            1

extern esp_netif_t                  *esp_netif_ap;
extern esp_netif_t                  *esp_netif_sta;
extern EventGroupHandle_t           s_wifi_event_group;


#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Performs the initial Wi-Fi subsystem setup at application startup.
     *
     * This function must be called once during system initialization
     * (typically at boot) to set up the foundational Wi-Fi components.
     * Unlike clean_start_wifi(), this function does not start the Wi-Fi driver,
     * but prepares the required infrastructure so that Wi-Fi can be started later.
     *
     * Operations performed:
     * - Initializes the default network interface (init_network_interface()).
     * - Loads Wi-Fi configuration from storage (init_wifi_config()).
     * - Creates and initializes the FreeRTOS event group used for Wi-Fi events (init_wifi_event_group()).
     *
     * @note This function should only be called once during startup.
     * Subsequent Wi-Fi lifecycle operations (start/stop/restart) should use
     * clean_start_wifi() and clean_stop_wifi().
     */
    void init_wifi(void);

    /**
     * @brief Cleanly stops and deinitializes the Wi-Fi subsystem.
     *
     * This function shuts down the Wi-Fi interface and releases all related
     * resources to ensure a consistent state before reinitialization.
     *
     * Operations performed:
     * - Stops the mDNS service (mdns_free()).
     * - Stops the Wi-Fi driver (esp_wifi_stop()).
     * - Deinitializes the Wi-Fi driver (esp_wifi_deinit()).
     * - Clears the default Wi-Fi driver and event handlers (esp_wifi_clear_default_wifi_driver_and_handlers()).
     * - Destroys the default Wi-Fi station interface (esp_netif_destroy_default_wifi()).
     *
     * This function should be called before reinitializing or restarting Wi-Fi
     * using clean_start_wifi(), for example after a deep/light sleep cycle
     * or when network connectivity must be fully reset.
     */
    void clean_stop_wifi(void);

    /**
     * @brief Initializes and starts the Wi-Fi subsystem in station mode.
     *
     * This function sets up the default Wi-Fi station interface, initializes
     * the Wi-Fi driver, and connects to the configured network.
     * It also restarts the mDNS service after Wi-Fi has been started.
     *
     * Operations performed:
     * - Loads Wi-Fi configuration via init_wifi_config().
     * - Creates the default Wi-Fi station interface (esp_netif_create_default_wifi_sta()).
     * - Sets the created interface as the default network interface.
     * - Initializes the Wi-Fi stack and configures it as station mode (wifi_init_sta()).
     * - Applies power-save mode (esp_wifi_set_ps(WIFI_PS_MIN_MODEM)).
     * - Starts the Wi-Fi driver (esp_wifi_start()).
     * - Restarts the mDNS service (start_mdns_service()).
     *
     * This function should be called after clean_stop_wifi() when resuming
     * connectivity, for example after waking up from sleep.
     */
    void clean_start_wifi(void);

    ////////////////////////////////////////////////////////////////////////////////
    //  AP MODE
    ////////////////////////////////////////////////////////////////////////////////
    /**
     * @brief Boot of a board that was never set up: starts the radio and opens the setup access point.
     *
     * Called by INIT_WIFI_CHECK when the board has no network to join. Starts the station idle, opens the
     * access point with wifi_ap_open() and starts mDNS.
     */
    void        wifi_start_ap(void);

    /**
     * @brief Opens the setup access point on a Wi-Fi driver whose station is started.
     *
     * Reads (or draws, the first time) the SSID and password of this board (ap_identity.h), switches to
     * AP+STA, applies WPA2-PSK on WIFI_AP_CHANNEL, puts the station on hold (no connection attempt and no
     * retry until PUT /wifi/connect or wifi_stop_ap()), drops an attempt in progress, shows the pairing
     * screen (SSID, password and QR) and waits for it to be drawn on the e-paper.
     * Used at the first boot and, on a button wake without a network, by CONFIG_BEGIN_ISR.
     *
     * @return ESP_OK, or the error that prevented the identity (nothing is opened then).
     */
    esp_err_t   wifi_ap_open(void);

    /**
     * @brief Turns the page of the setup screens: 1/2 "Get the app" and 2/2 the access point (SSID, password, QR).
     *
     * Called by the input task for a short press on a switch. wifi_start_ap() (the first boot) shows page 1/2 first,
     * wifi_ap_open() (a press that opens the setup) page 2/2.
     *
     * @return true if the press was taken (the access point is open and a setup page is on the display), false
     *         otherwise: the press then has its usual use (next screen).
     */
    bool        wifi_ap_flip_setup_page(void);

    /**
     * @brief Closes the setup access point (end of the setup window, CONFIG_EXIT).
     *
     * Back to station only. A station that is not connected is released and tries the saved network
     * at once, so that the normal cycle that follows goes on with the state of the network.
     * Does nothing when the access point is not open.
     */
    void        wifi_stop_ap(void);
    bool        wifi_ap_is_open(void);
    /* The Wi-Fi driver was stopped (clean_stop_wifi()): the access point is gone with it. */
    void        wifi_ap_driver_stopped(void);

    ////////////////////////////////////////////////////////////////////////////////
    //  STA MODE
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t   wifi_init_sta(void);
    esp_err_t   wifi_start_sta(void);
    esp_err_t   wifi_connect_prepare(void);
    esp_err_t   wifi_connect_begin(void);
    esp_err_t   wifi_connected_to(char *ssid);

    ////////////////////////////////////////////////////////////////////////////////
    //  WIFI EVENT
    ////////////////////////////////////////////////////////////////////////////////
    void        init_wifi_event_group(void);
    void        wifi_event_reset_retry(void);
    /* true: the station neither connects at its start nor retries (the setup access point is open);
     * false: normal behaviour. An attempt asked on purpose releases it. */
    void        wifi_event_hold_sta(bool hold);
    /* True while the station is started, so while the radio runs (what esp_random() needs). */
    bool        wifi_sta_is_started(void);
    void        wifi_event_driver_stopped(void);
    /* True while the station is on hold (see wifi_event_hold_sta()). */
    bool        wifi_event_sta_is_held(void);
    /* The next attempt is one scan: the retry budget of the event handler is used up, so a failure is recorded at once
     * (wifi_rejoin.c). The handler gives it back at the next GOT_IP or failure. */
    void        wifi_event_single_attempt(void);
    void        wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data);

    ////////////////////////////////////////////////////////////////////////////////
    //  REJOIN (wifi_rejoin.c, the policy is wifi_rejoin_policy.h)
    ////////////////////////////////////////////////////////////////////////////////
    /* While the configuration window is open (the HTTP server runs), a station that lost its network and gave up
     * tries it again, slowly and for as long as the window lasts: first 30 s after the failure, then 60 s, then every
     * 2 minutes. Never while the setup access point is open (the station stays idle then). Nothing runs outside the
     * window. No change of the HTTP API: GET /wifi/status shows `connecting` during a round. */
    void        wifi_rejoin_setup(void);                    /* once, by init_wifi_event_group() */
    void        wifi_rejoin_config_window(bool open);       /* the state machine: CONFIG_BEGIN* (true), CONFIG_EXIT (false) */
    void        wifi_rejoin_note_failed(void);              /* the station gave up (event handler, watchdog) */
    void        wifi_rejoin_note_connected(void);           /* the station got an address */
    void        wifi_rejoin_driver_stopped(void);           /* clean_stop_wifi() */

    ////////////////////////////////////////////////////////////////////////////////
    //  UTILS
    ////////////////////////////////////////////////////////////////////////////////
    void        start_mdns_service(void);
    esp_err_t   init_sntp(void);        /* the session has an address: starts SNTP and returns at once (SNTP.c) */
    void        stop_sntp(void);        /* the client of the session ends; clean_stop_wifi() calls it */
    esp_err_t   wifi_scan_ap(uint16_t *ap_max, uint16_t *ap_count, wifi_ap_record_t *ap_info);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
