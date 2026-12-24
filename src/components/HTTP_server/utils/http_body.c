#include "http_body.h"

http_body_result_t http_body_read(http_body_recv_fn recv, http_body_now_ms_fn now_ms, void *ctx, char *dst, size_t len)
{
    const int64_t start = now_ms(ctx);
    size_t received = 0;
    int timeouts = 0;

    while (received < len)
    {
        const int ret = recv(ctx, dst + received, len - received);
        if (ret > 0)
        {
            if ((size_t)ret > len - received)       /* a recv that returns more than it was asked: not ours to trust */
                return HTTP_BODY_BROKEN;
            received += (size_t)ret;
            timeouts = 0;
        }
        else if (ret == HTTP_BODY_RECV_TIMEOUT)
        {
            if (++timeouts >= HTTP_BODY_TIMEOUTS_MAX)
                return HTTP_BODY_TIMED_OUT;
        }
        else
            return HTTP_BODY_BROKEN;

        if (received < len && now_ms(ctx) - start > HTTP_BODY_DEADLINE_MS)
            return HTTP_BODY_TIMED_OUT;
    }
    return HTTP_BODY_OK;
}
