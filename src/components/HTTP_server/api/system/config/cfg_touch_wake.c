#include "API_system.h"
#include "cfg_touch_wake_body.h"
#include "touch_wake_env.h"
#include "touch_wake_store.h"
#include <string.h>

static const char *TAG = "/api/system/config/touch-wake";

/* What the board answers for the setting `cfg`: the board as it is now (touch controller, battery, clock), the decision of the pure
 * rule (touch_wake_decide()). */
static esp_err_t send_state(httpd_req_t *req, const touch_wake_cfg_t *cfg)
{
    touch_wake_decision_t decision;
    touch_wake_env_t env;
    touch_wake_status_now(cfg, &decision, &env);

    char *json = cfg_touch_wake_body_print(cfg, env.available, &decision);
    if (json == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    free(json);
    return ESP_OK;
}

/* GET /api/system/config/touch-wake: the setting, and whether the touch screen would wake the board if it went to sleep now.
 * A setting that cannot be read (damaged, another version) is the default: off, no range (touch_wake_store_load()). */
esp_err_t touch_wake_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");
    touch_wake_cfg_t cfg;
    touch_wake_store_load(&cfg);
    return send_state(req, &cfg);
}

/* POST /api/system/config/touch-wake {"enabled": bool, "ranges": [{"start","end"[,"days"]}]}: switches the wake-up on or off and/or
 * replaces the list of hours. Nothing is stored when the request is refused; the 200 body is what GET now answers. It applies from the
 * end of the configuration session (the setting is read when the board goes to sleep: lot 2). */
esp_err_t touch_wake_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST");

    if (req->content_len == 0)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    /* On the heap: the stack of the HTTP task is 4096 bytes, and the parser of cJSON needs a part of it for the nested body. */
    char *content = NULL;
    if (read_http_request_content(req, &content, HTTP_BODY_MAX_TOUCH_WAKE) != ESP_OK)
        return ESP_FAIL;

    touch_wake_request_t request;
    char why[CFG_TOUCH_WAKE_WHY_MAX];
    bool parsed = cfg_touch_wake_body_parse(content, &request, why, sizeof(why));
    free(content);
    if (!parsed)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
        return ESP_FAIL;
    }

    touch_wake_cfg_t stored, next;
    touch_wake_store_load(&stored);
    touch_wake_env_t env;
    touch_wake_env_get(&env);
    if (!cfg_touch_wake_apply(&stored, &request, env.available, &next, why, sizeof(why)))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
        return ESP_FAIL;
    }

    esp_err_t err = touch_wake_store_save(&next);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "the setting was not stored: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS error");
        return err;
    }
    return send_state(req, &next);
}
