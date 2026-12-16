#include "epd_plane_write.h"

#include <string.h>

void epd_plane_write(const epd_plane_ops_t *ops, uint8_t command,
                     const uint8_t *src, size_t len,
                     uint8_t *bounce, size_t bounce_size,
                     epd_plane_stats_t *stats)
{
    epd_plane_stats_t st = {0, 0, 0};
    size_t pos = 0;

    ops->cmd(ops->ctx, command);

    if (bounce != NULL && bounce_size > 0) {
        while (pos < len) {
            size_t n = len - pos;
            if (n > bounce_size) {
                n = bounce_size;
            }
            memcpy(bounce, src + pos, n);
            if (ops->data_block(ops->ctx, bounce, n) != 0) {
                st.block_failed = 1; /* nothing of this block went out: send it and the rest alone */
                break;
            }
            st.blocks++;
            pos += n;
        }
    }

    for (; pos < len; pos++) {
        ops->data_byte(ops->ctx, src[pos]);
        st.bytes_single++;
    }

    if (stats != NULL) {
        *stats = st;
    }
}
