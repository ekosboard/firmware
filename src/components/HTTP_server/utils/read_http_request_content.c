#include "HTTP_server.h"
#include "http_body.h"
#include "esp_timer.h"

/* The pure part (http_body.c) is told what a timeout looks like with a number of its own. */
_Static_assert(HTTP_BODY_RECV_TIMEOUT == HTTPD_SOCK_ERR_TIMEOUT, "http_body.h and esp_http_server.h disagree on the timeout code");

static int recv_from_request(void *ctx, char *buf, size_t len)
{
    return httpd_req_recv((httpd_req_t *)ctx, buf, len);
}

static int64_t now_ms(void *ctx)
{
    (void)ctx;
    return esp_timer_get_time() / 1000;
}

/* Reads exactly `len` bytes of the body of the request into `buf` (see http_body.h: it gives up on a client that stalls).
 * On failure the answer is already sent (408 when the client stalled, 500 when the connection broke) and ESP_FAIL is returned:
 * the handler returns it as is. */
esp_err_t http_body_recv_all(httpd_req_t *req, char *buf, size_t len)
{
    switch (http_body_read(recv_from_request, now_ms, req, buf, len))
    {
        case HTTP_BODY_OK:
            return ESP_OK;

        case HTTP_BODY_TIMED_OUT:
            ESP_LOGW("HTTP body", "the client stopped sending its body, request given up");
            httpd_resp_send_err(req, HTTPD_408_REQ_TIMEOUT, "Request body timeout");
            return ESP_FAIL;

        case HTTP_BODY_BROKEN:
        default:
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to read the request body");
            return ESP_FAIL;
    }
}

/* Read the whole body of an HTTP request into a new buffer. */
/* @Parameters: */
/*     - content Pointer to a char* that receives the body, NUL-terminated, malloc'd: the caller frees it (also when the body */
/*       is not valid JSON, not a string, too long: every path of every handler). NULL on failure. */
/*     - max_len The largest body this route accepts (HTTP_BODY_MAX_*); the announced Content-Length is checked against it */
/*       before anything is allocated. */
/* @Return: */
/*     - ESP_OK: Successfully read the content (an empty body gives ""). */
/*     - ESP_FAIL: The body is too large, the client stalled or the connection broke, or no memory: the answer (400, 408 or */
/*       500) is already sent. */
esp_err_t read_http_request_content(httpd_req_t *req, char **content, size_t max_len)
{
    if (!req || !content)
        return ESP_FAIL;
    *content = NULL;

    if (req->content_len > max_len)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body too large");
        return ESP_FAIL;
    }

    *content = calloc(req->content_len + 1, sizeof(char));
    if (!*content)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Memory allocation failed");
        return ESP_FAIL;
    }

    if (http_body_recv_all(req, *content, req->content_len) != ESP_OK)
    {
        free(*content);
        *content = NULL;
        return ESP_FAIL;
    }

    return ESP_OK;
}
