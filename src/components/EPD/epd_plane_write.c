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

void epd_area_write(const epd_plane_ops_t *ops, uint8_t command,
                    const uint8_t *src, size_t stride, size_t rows, size_t row_bytes,
                    uint8_t *bounce, size_t bounce_size,
                    epd_plane_stats_t *stats)
{
    epd_plane_stats_t st = {0, 0, 0};
    size_t fill = 0;
    int use_blocks = (bounce != NULL && bounce_size > 0);

    ops->cmd(ops->ctx, command);

    for (size_t r = 0; r < rows; r++) {
        const uint8_t *p = src + r * stride;
        size_t left = row_bytes;

        while (left > 0) {
            if (!use_blocks) {
                ops->data_byte(ops->ctx, *p++);
                st.bytes_single++;
                left--;
                continue;
            }
            size_t n = bounce_size - fill;
            if (n > left) {
                n = left;
            }
            memcpy(bounce + fill, p, n);
            fill += n;
            p += n;
            left -= n;
            if (fill == bounce_size) {
                if (ops->data_block(ops->ctx, bounce, fill) == 0) {
                    st.blocks++;
                } else {
                    st.block_failed = 1; /* nothing of it went out: send those bytes alone, then the rest */
                    use_blocks = 0;
                    for (size_t i = 0; i < fill; i++) {
                        ops->data_byte(ops->ctx, bounce[i]);
                    }
                    st.bytes_single += fill;
                }
                fill = 0;
            }
        }
    }

    if (use_blocks && fill > 0) {
        if (ops->data_block(ops->ctx, bounce, fill) == 0) {
            st.blocks++;
        } else {
            st.block_failed = 1;
            for (size_t i = 0; i < fill; i++) {
                ops->data_byte(ops->ctx, bounce[i]);
            }
            st.bytes_single += fill;
        }
    }

    if (stats != NULL) {
        *stats = st;
    }
}

void epd_fill_write(const epd_plane_ops_t *ops, uint8_t command, uint8_t value, size_t len,
                    uint8_t *bounce, size_t bounce_size,
                    epd_plane_stats_t *stats)
{
    epd_plane_stats_t st = {0, 0, 0};
    size_t pos = 0;

    ops->cmd(ops->ctx, command);

    if (bounce != NULL && bounce_size > 0) {
        memset(bounce, value, len < bounce_size ? len : bounce_size);
        while (pos < len) {
            size_t n = len - pos;
            if (n > bounce_size) {
                n = bounce_size;
            }
            if (ops->data_block(ops->ctx, bounce, n) != 0) {
                st.block_failed = 1;
                break;
            }
            st.blocks++;
            pos += n;
        }
    }

    for (; pos < len; pos++) {
        ops->data_byte(ops->ctx, value);
        st.bytes_single++;
    }

    if (stats != NULL) {
        *stats = st;
    }
}
