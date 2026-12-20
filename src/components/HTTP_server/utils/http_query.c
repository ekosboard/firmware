#include "HTTP_server.h"
#include "UI.h"

static const char *TAG = "http query";

/* The `?screen=N` of PUT /api/ui/widgets and GET /api/ui/screens/layout: *screen_id is N, or 0 when the request has no `screen`
 * (what both routes always did). Anything that is not 1 to 3 digits below MAX_SCREEN, or that does not fit the buffers (a
 * value of 16 characters or more, a query string of 64 bytes or more: `screen` may be in the part that was cut), answers 400
 * here and returns ESP_FAIL; before, the value was cast to uint8_t before its range was checked (`screen=256` was screen 0),
 * and a value that did not fit was silently ignored (`screen=99999999999999999999` was screen 0). */
esp_err_t http_query_screen_id(httpd_req_t *req, uint8_t *screen_id)
{
    char query[64] = {0};
    char screen_param[16] = {0};
    *screen_id = 0;

    esp_err_t err = httpd_req_get_url_query_str(req, query, sizeof(query));
    if (err == ESP_OK)
        err = httpd_query_key_value(query, "screen", screen_param, sizeof(screen_param));

    if (err == ESP_OK)
    {
        if (http_screen_id_from_query(screen_param, MAX_SCREEN, screen_id))
            return ESP_OK;
    }
    else if (err != ESP_ERR_HTTPD_RESULT_TRUNC)
        return ESP_OK;          /* no query string, or no `screen` in it */

    char msg[50];
    snprintf(msg, sizeof(msg), "Invalid screen query, device MAX_SCREEN: %d", MAX_SCREEN);
    ESP_LOGW(TAG, "refused: %s", msg);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, msg);
    return ESP_FAIL;
}
