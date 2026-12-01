#include "ap_password.h"

#include <stdio.h>
#include <string.h>

/* A byte is usable when it is below the largest multiple of the alphabet size that fits in 256
 * (248 for 31 symbols): `byte % 31` is then uniform. The 8 bytes above it are drawn again. */
#define AP_REJECT_LIMIT         (256 - (256 % AP_ALPHABET_LEN))

/* A working source gives an unusable byte 8 times in 256, so 256 bytes (16 refills) are far more than
 * the 10 symbols ever need: past that, the source is stuck. */
#define AP_MAX_BYTES_DRAWN      256

_Static_assert(AP_ALPHABET_LEN == 31, "the alphabet is a-z without o l i, plus 2-9: 31 symbols");
_Static_assert(AP_PASSWORD_LEN >= 8, "WPA2-PSK needs at least 8 characters");

static void wipe(void *p, size_t len)
{
    volatile uint8_t *v = p;
    while (len--)
        *v++ = 0;
}

bool ap_password_generate(char out[AP_PASSWORD_LEN + 1], ap_rng_fill_t rng)
{
    uint8_t pool[16];
    size_t  pool_pos = sizeof(pool);    /* empty: forces the first refill */
    size_t  drawn = 0;
    size_t  n = 0;

    if (out == NULL || rng == NULL)
        return false;

    while (n < AP_PASSWORD_LEN)
    {
        if (pool_pos == sizeof(pool))
        {
            if (drawn >= AP_MAX_BYTES_DRAWN)
            {
                wipe(pool, sizeof(pool));
                wipe(out, AP_PASSWORD_LEN + 1);
                return false;
            }
            rng(pool, sizeof(pool));
            drawn += sizeof(pool);
            pool_pos = 0;
        }

        uint8_t b = pool[pool_pos++];
        if (b >= AP_REJECT_LIMIT)
            continue;
        out[n++] = AP_PASSWORD_ALPHABET[b % AP_ALPHABET_LEN];
    }
    out[n] = '\0';

    wipe(pool, sizeof(pool));
    return true;
}

bool ap_password_is_valid(const char *s)
{
    if (s == NULL || strlen(s) != AP_PASSWORD_LEN)
        return false;
    for (size_t i = 0; i < AP_PASSWORD_LEN; i++)
    {
        if (memchr(AP_PASSWORD_ALPHABET, s[i], AP_ALPHABET_LEN) == NULL)
            return false;
    }
    return true;
}

void ap_ssid_from_mac(const uint8_t mac[6], char out[AP_SSID_MAX_LEN + 1])
{
    snprintf(out, AP_SSID_MAX_LEN + 1, AP_SSID_PREFIX "%02X%02X", mac[4], mac[5]);
}

int ap_qr_payload(char *out, size_t out_size, const char *ssid, const char *password)
{
    int len = snprintf(out, out_size, "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
    if (len < 0 || (size_t)len >= out_size)
        return -1;
    return len;
}
