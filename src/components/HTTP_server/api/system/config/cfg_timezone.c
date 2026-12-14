#include "API_system.h"
#include "timezone_config.h"
#include "cJSON.h"
#include <string.h>

static const char *TAG = "/api/system/config/timezone";

/* {"posix_tz":"<63>","iana_tz":"<40>"} is about 130 bytes; more is not a request of ours. */
#define TZ_BODY_MAX     384

/* The answer of GET and POST: what is stored now (or the default). iana_tz is left out when there is no label. */
static esp_err_t send_current(httpd_req_t *req)
{
    char posix[TZ_POSIX_BUF], iana[TZ_IANA_BUF];
    timezone_config_get(posix, iana, NULL);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }
    cJSON_AddStringToObject(root, "posix_tz", posix);
    if (iana[0] != '\0')
        cJSON_AddStringToObject(root, "iana_tz", iana);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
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

esp_err_t timezone_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");
    return send_current(req);
}

/* POST /api/system/config/timezone {"posix_tz": "...", "iana_tz": "..."}  (iana_tz optional) */
esp_err_t timezone_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST");

    if (req->content_len == 0)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    if (req->content_len > TZ_BODY_MAX)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body too large");
        return ESP_FAIL;
    }

    char buf[TZ_BODY_MAX + 1];
    size_t received = 0;
    while (received < req->content_len)
    {
        int ret = httpd_req_recv(req, buf + received, req->content_len - received);
        if (ret == HTTPD_SOCK_ERR_TIMEOUT)
            continue;
        if (ret <= 0)
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
            return ESP_FAIL;
        }
        received += (size_t)ret;
    }
    buf[received] = '\0';

    /* One flat object: the parser of cJSON recurses once per nesting level, and a deep body overflows the
     * stack of the HTTP task (see "Known issues" in CLAUDE.md). Nothing legitimate here has a brace or a bracket
     * inside a string either. */
    int braces = 0;
    for (size_t i = 0; i < received; i++)
    {
        if (buf[i] == '[' || buf[i] == ']')
            braces = 100;
        else if (buf[i] == '{')
            braces++;
    }
    cJSON *root = (braces == 1) ? cJSON_Parse(buf) : NULL;
    if (root == NULL)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON *posix = cJSON_GetObjectItemCaseSensitive(root, "posix_tz");
    const cJSON *iana = cJSON_GetObjectItemCaseSensitive(root, "iana_tz");

    if (!cJSON_IsString(posix))
    {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "posix_tz must be a string");
        return ESP_FAIL;
    }
    if (iana != NULL && !cJSON_IsNull(iana) && !cJSON_IsString(iana))
    {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "iana_tz must be a string");
        return ESP_FAIL;
    }

    /* An empty label is a refused one ("1 to 40 characters" in the spec); timezone_config_set() reads "" as none */
    if (cJSON_IsString(iana) && iana->valuestring[0] == '\0')
    {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, tz_check_str(TZ_ERR_IANA));
        return ESP_FAIL;
    }

    tz_check_t why = TZ_OK;
    esp_err_t err = timezone_config_set(posix->valuestring, cJSON_IsString(iana) ? iana->valuestring : NULL, &why);
    cJSON_Delete(root);

    if (err == ESP_ERR_INVALID_ARG)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, tz_check_str(why));     /* posix_tz or iana_tz refused */
        return ESP_FAIL;
    }
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "timezone not stored: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS error");
        return err;
    }

    return send_current(req);
}
