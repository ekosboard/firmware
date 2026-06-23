#ifndef NVS_AUTH_H
#define NVS_AUTH_H

#include "esp_err.h"
#include <stdint.h>

typedef enum auth_mode_s {
    AUTH_MODE_DISABLED = 0,
    AUTH_MODE_ENABLED  = 1,
} auth_mode_t;

typedef struct auth_config_s {
    auth_mode_t mode;
    char        token[65];
} auth_config_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Initializes cfg with default values (mode=DISABLED, random token). */
    void nvs_auth_config_set_defaults(auth_config_t *cfg);

    /* Loads auth config from NVS. Falls back to defaults if namespace not found. */
    esp_err_t nvs_auth_config_load(auth_config_t *cfg);

    /* Saves full auth config to NVS. */
    esp_err_t nvs_auth_config_save(const auth_config_t *cfg);

    /* Reads current auth mode from NVS. */
    esp_err_t nvs_auth_config_get_mode(auth_mode_t *mode);

    /* Persists auth mode to NVS. */
    esp_err_t nvs_auth_config_set_mode(auth_mode_t mode);

    /* Reads current token from NVS into buff. */
    esp_err_t nvs_auth_config_get_token(char *buff, size_t len);

    /* Persists a user-provided token to NVS. */
    esp_err_t nvs_auth_config_set_token(const char *token);

    /* Generates a new random token and persists it to NVS. */
    esp_err_t nvs_auth_config_regenerate_token(void);

#ifdef __cplusplus
}
#endif

#endif /* NVS_AUTH_H */
