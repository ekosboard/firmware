/**
 * @file epd_plane_write.h
 * @brief Sends one RAM plane of the e-paper (a command, then its bytes) in blocks.
 *
 * Pure C, no ESP-IDF call: the SPI is reached through the callbacks of epd_plane_ops_t, so
 * the host test can compare what it emits with the old byte-by-byte loop.
 *
 * The bytes go out in the same order, with the same command, as the loop
 * `cmd(c); for (i...) data_byte(src[i]);`. Only the number of SPI transactions changes.
 */
#ifndef EPD_PLANE_WRITE_H
#define EPD_PLANE_WRITE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *ctx;
    void (*cmd)(void *ctx, uint8_t command);
    void (*data_byte)(void *ctx, uint8_t value);
    /** Sends n bytes of `block` in ONE transaction. Returns 0 when the block went out, else non-zero.
     *  A non-zero answer must mean that nothing of the block was sent (setup refused). */
    int (*data_block)(void *ctx, const uint8_t *block, size_t n);
} epd_plane_ops_t;

typedef struct {
    size_t blocks;       /**< transactions of a block that went out */
    size_t bytes_single; /**< bytes sent one by one (no bounce buffer, or after a refused block) */
    int    block_failed; /**< 1 when a block was refused and the rest of the plane went byte by byte */
} epd_plane_stats_t;

/**
 * @param bounce      internal DMA-capable buffer of `bounce_size` bytes (the source may be in PSRAM,
 *                    it is copied block by block), or NULL: then every byte goes alone, as before.
 * @param stats       may be NULL.
 */
void epd_plane_write(const epd_plane_ops_t *ops, uint8_t command,
                     const uint8_t *src, size_t len,
                     uint8_t *bounce, size_t bounce_size,
                     epd_plane_stats_t *stats);

/**
 * Same as epd_plane_write() for a rectangle of a framebuffer: `rows` rows of `row_bytes` bytes, the
 * row r starting at src + r * stride. The stream is the one of
 * `cmd(c); for r: for i < row_bytes: data_byte(src[r * stride + i]);`.
 * Rows are packed one after the other in the bounce buffer, so the block boundaries do not follow
 * the rows. When a block is refused, its bytes (still in the bounce buffer) go out one by one, then
 * the rest of the rectangle: order and content are kept.
 */
void epd_area_write(const epd_plane_ops_t *ops, uint8_t command,
                    const uint8_t *src, size_t stride, size_t rows, size_t row_bytes,
                    uint8_t *bounce, size_t bounce_size,
                    epd_plane_stats_t *stats);

/**
 * Same stream as `cmd(c); for i < len: data_byte(value);`, sent in blocks of the bounce buffer
 * (filled with `value`). NULL bounce buffer, or a refused block: the rest goes byte by byte.
 */
void epd_fill_write(const epd_plane_ops_t *ops, uint8_t command, uint8_t value, size_t len,
                    uint8_t *bounce, size_t bounce_size,
                    epd_plane_stats_t *stats);

#endif
