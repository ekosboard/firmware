#include "http_validate.h"

#include <string.h>

bool http_screen_id_from_number(double value, int max, uint8_t *out)
{
    if (out == NULL || max < 1 || max > 255)
        return false;
    if (!(value >= 0.0 && value < (double)max))        /* also false for NaN */
        return false;
    if (value != (double)(int)value)       /* 0 <= value < 256 here: the cast is exact */
        return false;
    *out = (uint8_t)value;
    return true;
}

bool http_screen_id_from_query(const char *text, int max, uint8_t *out)
{
    if (text == NULL || out == NULL || max < 1 || max > 255)
        return false;
    int value = 0;
    size_t digits = 0;
    for (const char *p = text; *p != '\0'; p++)
    {
        if (*p < '0' || *p > '9' || ++digits > 3)
            return false;
        value = value * 10 + (*p - '0');
    }
    if (digits == 0 || value >= max)
        return false;
    *out = (uint8_t)value;
    return true;
}

bool http_wifi_credentials_check(const char *ssid, const char *password, const char **why)
{
    if (ssid == NULL || password == NULL)
        return false;
    if (strlen(ssid) > HTTP_WIFI_SSID_MAX)
    {
        if (why)
            *why = "ssid must be at most 32 bytes";
        return false;
    }
    if (strlen(password) > HTTP_WIFI_PASSWORD_MAX)
    {
        if (why)
            *why = "password must be at most 64 bytes";
        return false;
    }
    return true;
}

bool http_hostname_check(const char *hostname)
{
    return hostname != NULL && strlen(hostname) <= 31;
}
