#include "http_auth.h"
#include "http_auth_policy.h"
#include "nvs_auth.h"
#include "wifi.h"
#include "esp_log.h"
#include "http_parser.h"
#include "lwip/sockets.h"
#include <string.h>

static const char *TAG = "http_auth";

esp_err_t check_auth(httpd_req_t *req)
{
    auth_mode_t mode;
    esp_err_t err = nvs_auth_config_get_mode(&mode);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to read auth mode: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Auth error");
        return ESP_FAIL;
    }

    if (mode == AUTH_MODE_DISABLED)
        return ESP_OK;

    char auth_header[128];
    if (httpd_req_get_hdr_value_str(req, "Authorization", auth_header, sizeof(auth_header)) != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Missing token");
        return ESP_FAIL;
    }

    if (strncmp(auth_header, "Bearer ", 7) != 0)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Invalid token format");
        return ESP_FAIL;
    }

    char stored_token[65];
    err = nvs_auth_config_get_token(stored_token, sizeof(stored_token));
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to read token: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Auth error");
        return ESP_FAIL;
    }

    if (strcmp(auth_header + 7, stored_token) != 0)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Invalid token");
        return ESP_FAIL;
    }

    return ESP_OK;
}

/* The address in a socket address, when it is an IPv4 one (the server listens on an IPv6 socket, where an
 * IPv4 client appears as ::ffff:a.b.c.d). */
static bool sockaddr_ip4(const struct sockaddr_storage *ss, uint32_t *ip4)
{
    if (ss->ss_family == AF_INET)
    {
        *ip4 = ((const struct sockaddr_in *)ss)->sin_addr.s_addr;
        return true;
    }
    if (ss->ss_family == AF_INET6)
        return http_auth_ip4_from_v6_mapped(((const struct sockaddr_in6 *)ss)->sin6_addr.s6_addr, ip4);
    return false;
}

/* True when the connection of this request was accepted by the setup access point: it is open (a short
 * window after a press on a switch, or the first boot), the client called the address of the access point
 * and has an address of its subnet. Not a proof of the interface the packets came through (lwIP does not
 * give it to a handler), but a client of the home network cannot get there: its connection ends on the
 * station address, and a packet forged to the access point address with an address of the access point
 * subnet gets its answers on the access point, not back. Any doubt (no socket, IPv6 client) is "no". */
static bool request_on_setup_ap(httpd_req_t *req)
{
    uint32_t ap_ip, ap_mask;
    if (!wifi_ap_get_addr(&ap_ip, &ap_mask))
        return false;

    int fd = httpd_req_to_sockfd(req);
    if (fd < 0)
        return false;

    struct sockaddr_storage local, peer;
    socklen_t local_len = sizeof(local), peer_len = sizeof(peer);
    if (getsockname(fd, (struct sockaddr *)&local, &local_len) != 0 ||
        getpeername(fd, (struct sockaddr *)&peer, &peer_len) != 0)
        return false;

    uint32_t local_ip, peer_ip;
    if (!sockaddr_ip4(&local, &local_ip) || !sockaddr_ip4(&peer, &peer_ip))
        return false;

    return http_auth_addr_on_setup_ap(local_ip, peer_ip, ap_ip, ap_mask);
}

static http_auth_method_t method_of(const httpd_req_t *req)
{
    switch (req->method)
    {
        case HTTP_GET:  return HTTP_AUTH_METHOD_GET;
        case HTTP_POST: return HTTP_AUTH_METHOD_POST;
        case HTTP_PUT:  return HTTP_AUTH_METHOD_PUT;
        default:        return HTTP_AUTH_METHOD_OTHER;
    }
}

esp_err_t http_auth_guard(httpd_req_t *req)
{
    switch (http_auth_policy_for(req->uri, method_of(req)))
    {
        case HTTP_AUTH_OPEN:
            return ESP_OK;

        case HTTP_AUTH_OPEN_ON_SETUP_AP:
            if (request_on_setup_ap(req))
            {
                ESP_LOGI(TAG, "%s: request from the setup access point, no token needed", req->uri);
                return ESP_OK;
            }
            return check_auth(req);

        case HTTP_AUTH_TOKEN_REQUIRED:
        default:
            return check_auth(req);
    }
}
