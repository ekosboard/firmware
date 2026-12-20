#ifndef HTTP_VALIDATE_H
#define HTTP_VALIDATE_H

/* Checks of the values the API reads, without any ESP-IDF call so that gcc on the host tests them (tests/host/run.sh). */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* A screen number from a JSON number (POST screens/active, screens/refresh, an entry of screens/schedule). True when `value`
     * is a whole number in [0, max): *out is it. The number was cast to uint8_t BEFORE the range check, so 257 became screen 1,
     * -255 became 1 and 1.5 became 1. `value` is the valuedouble of the cJSON item, not its valueint (which saturates). */
    bool    http_screen_id_from_number(double value, int max, uint8_t *out);

    /* A screen number from a query string (`?screen=1` of PUT widgets and GET screens/layout). True for 1 to 3 decimal digits and
     * nothing else (no sign, no blank, no `0x`, no empty value) whose value is in [0, max): *out is it. strtoul() took `-253` for
     * 3 (it wraps), `+1`, ` 1` and a value that cast to uint8_t (`256` was screen 0), and read a stale errno. */
    bool    http_screen_id_from_query(const char *text, int max, uint8_t *out);

    /* Longest SSID (bytes) and password (bytes) of a Wi-Fi network: wifi_config_t holds 32 and 64, and the stored copies are
     * the buffers of wifi_switch_request_t (32 + NUL, 64 + NUL). Longer is refused; it was cut (switch) or stored and never
     * read back (credentials). */
#define HTTP_WIFI_SSID_MAX      32
#define HTTP_WIFI_PASSWORD_MAX  64

    /* True when `ssid` has at most HTTP_WIFI_SSID_MAX bytes and `password` at most HTTP_WIFI_PASSWORD_MAX. Otherwise false and
     * *why is the text of the 400 (a static string). Empty values are not refused here (they never were). NULL is false. */
    bool    http_wifi_credentials_check(const char *ssid, const char *password, const char **why);

    /* True when `hostname` fits the 31 bytes the board stores for it (device_info_t holds 32 with the NUL). */
    bool    http_hostname_check(const char *hostname);

#ifdef __cplusplus
}
#endif

#endif /* HTTP_VALIDATE_H */
