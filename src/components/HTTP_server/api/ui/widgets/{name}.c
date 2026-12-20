#include "API_ui.h"
#include "widget_name.h"

static const char *TAG = "/api/ui/widgets/{name}";

#define WIDGETS_URI_PREFIX "/api/ui/widgets/"

esp_err_t get_widget_template_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");

    /* The name is a file name under template/: refuse anything else ('/', "..", nothing at all) before it is put in
     * a path. */
    const size_t prefix_len = strlen(WIDGETS_URI_PREFIX);
    const size_t path_len = http_uri_path_len(req->uri);
    if (!http_uri_has_prefix(req->uri, WIDGETS_URI_PREFIX) || path_len - prefix_len > WIDGET_TEMPLATE_NAME_MAX_LEN)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid widget name");
        return ESP_FAIL;
    }
    /* the name is the path after the prefix: a query string (`?x=1`) is not part of it */
    char name[WIDGET_TEMPLATE_NAME_MAX_LEN + 1];
    memcpy(name, req->uri + prefix_len, path_len - prefix_len);
    name[path_len - prefix_len] = '\0';
    if (!widget_template_name_is_valid(name))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid widget name");
        return ESP_FAIL;
    }

    char full_path[256];
    snprintf(full_path, sizeof(full_path),"%s/%s/%s", LFS_BASE_PATH, LFS_TEMPLATE_DIR, name);

    cJSON *widget_template_json = read_json_file(full_path);
    if (widget_template_json == NULL) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Widget not found");
        return ESP_FAIL;
    }

    // Créer la réponse JSON
    char *response_str = cJSON_Print(widget_template_json);
    if (response_str == NULL)
    {
        cJSON_Delete(widget_template_json);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    httpd_resp_send(req, response_str, strlen(response_str));
    free(response_str);
    cJSON_Delete(widget_template_json);

    return ESP_OK;
}
