#ifndef AP_PASSWORD_H
#define AP_PASSWORD_H

/* Identity of the setup access point (D6): the pure part, with no ESP-IDF dependency so that it can be
 * compiled and checked on a host (see ap_password.c).
 *
 * - SSID: "EKOS-Connect-XXXX", XXXX = the last 4 hex digits of the station base MAC, uppercase.
 * - Password: AP_PASSWORD_LEN characters drawn at random from AP_PASSWORD_ALPHABET (lowercase letters
 *   and digits without the ambiguous 0 o 1 l i: 31 symbols), WPA2-PSK.
 * - QR code: the usual "WIFI:T:WPA;S:<ssid>;P:<password>;;" string. Neither alphabet holds a character
 *   that the format asks to escape (\ ; , " :), so nothing is escaped. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AP_PASSWORD_LEN         10
#define AP_PASSWORD_ALPHABET    "abcdefghjkmnpqrstuvwxyz23456789"
#define AP_ALPHABET_LEN         (sizeof(AP_PASSWORD_ALPHABET) - 1)

#define AP_SSID_PREFIX          "EKOS-Connect-"
#define AP_SSID_MAX_LEN         17      /* 13 for the prefix + 4 hex digits; the 802.11 limit is 32 */

/* "WIFI:T:WPA;S:" + SSID + ";P:" + password + ";;" + NUL, with room to spare. */
#define AP_QR_MAX_LEN           64

#ifdef __cplusplus
extern "C" {
#endif

    /* A source of random bytes with the signature of esp_fill_random(). */
    typedef void (*ap_rng_fill_t)(void *buf, size_t len);

    /* Draws a password into out (AP_PASSWORD_LEN characters and a NUL). Every symbol is equally likely:
     * a byte is kept only when it falls in the largest multiple of the alphabet size, the others are
     * thrown away (no modulo bias). Returns false, with out emptied, when rng gives so many unusable
     * bytes that it must be broken. */
    bool    ap_password_generate(char out[AP_PASSWORD_LEN + 1], ap_rng_fill_t rng);

    /* True when s is exactly AP_PASSWORD_LEN characters of the alphabet. */
    bool    ap_password_is_valid(const char *s);

    /* "EKOS-Connect-" and the last two bytes of the station base MAC (esp_read_mac(ESP_MAC_WIFI_STA)). */
    void    ap_ssid_from_mac(const uint8_t mac[6], char out[AP_SSID_MAX_LEN + 1]);

    /* The QR string for ssid and password. Returns its length, or -1 if it does not fit in out_size. */
    int     ap_qr_payload(char *out, size_t out_size, const char *ssid, const char *password);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
