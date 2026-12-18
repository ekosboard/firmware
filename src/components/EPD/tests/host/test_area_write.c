/* Host test of epd_area_write() and epd_fill_write(): the stream they emit must be the one of the
 * old loops of epd_GDEY075T7.c (reference copies below, kept as they were). */
#include "epd_plane_write.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EPD_WIDTH 800
#define EPD_HEIGHT 480
#define EPD_ARRAY 48000

enum { EV_CMD = 1, EV_DATA = 2 };

typedef struct {
    uint16_t *ev;
    size_t n, cap;
    size_t blocks_seen;
    size_t fail_at_block; /* 1-based, 0 = never */
    size_t max_block;
    const uint8_t *bounce;
    int bad_ptr;
    int fail_all;         /* every block refused */
} rec_t;

static void push(rec_t *r, int kind, uint8_t v)
{
    if (r->n == r->cap) {
        r->cap = r->cap ? r->cap * 2 : 1024;
        r->ev = realloc(r->ev, r->cap * sizeof(*r->ev));
        if (!r->ev) abort();
    }
    r->ev[r->n++] = (uint16_t)(kind << 8 | v);
}
static void f_cmd(void *c, uint8_t v) { push(c, EV_CMD, v); }
static void f_byte(void *c, uint8_t v) { push(c, EV_DATA, v); }
static int f_block(void *c, const uint8_t *b, size_t n)
{
    rec_t *r = c;
    if (r->bounce && b != r->bounce) r->bad_ptr = 1;
    if (n == 0 || n > r->max_block) r->bad_ptr = 1;
    r->blocks_seen++;
    if (r->fail_all || (r->fail_at_block && r->blocks_seen == r->fail_at_block)) return 1;
    for (size_t i = 0; i < n; i++) push(r, EV_DATA, b[i]);
    return 0;
}

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- reference: EPD_Dis_Part of dev (c915318), data part only, same types and arithmetic ---- */
static void ref_dis_part(rec_t *r, uint32_t x, uint32_t y, const uint8_t *data, uint32_t h, uint32_t w)
{
    const uint32_t stride = EPD_WIDTH / 8;
    const uint32_t x_byte = x / 8;
    const uint32_t w_bytes = w / 8;
    const uint32_t offset = (y * stride) + x_byte;
    const unsigned char *zone_data = data + offset;

    f_cmd(r, 0x13);
    for (uint32_t line = 0; line < h; line++) {
        const unsigned char *line_data = zone_data + (line * stride);
        for (uint32_t col = 0; col < w_bytes; col++)
            f_byte(r, line_data[col]);
    }
}

/* ---- the new code, called as EPD_Dis_Part calls it ---- */
static void new_dis_part(rec_t *r, uint32_t x, uint32_t y, const uint8_t *data, uint32_t h, uint32_t w,
                         uint8_t *bounce, size_t bsize, epd_plane_stats_t *st)
{
    const uint32_t stride = EPD_WIDTH / 8;
    const uint32_t x_byte = x / 8;
    const uint32_t w_bytes = w / 8;
    const uint32_t offset = (y * stride) + x_byte;
    const unsigned char *zone_data = data + offset;
    epd_plane_ops_t ops = { r, f_cmd, f_byte, f_block };
    epd_area_write(&ops, 0x13, zone_data, stride, h, w_bytes, bounce, bsize, st);
}

static uint8_t fb[EPD_ARRAY];
static uint8_t *bounce_buf;

static size_t expected_blocks(size_t total, size_t bsize) { return (total + bsize - 1) / bsize; }

static void area_case(uint32_t x, uint32_t y, uint32_t w, uint32_t h, size_t bsize, size_t fail_at, int fail_all, int use_bounce)
{
    rec_t ref = {0}, got = {0};
    ref_dis_part(&ref, x, y, fb, h, w);

    got.max_block = bsize;
    got.fail_at_block = fail_at;
    got.fail_all = fail_all;
    got.bounce = use_bounce ? bounce_buf : NULL;
    epd_plane_stats_t st = {99, 99, 99};
    new_dis_part(&got, x, y, fb, h, w, use_bounce ? bounce_buf : NULL, bsize, &st);

    CHECK(got.n == ref.n && memcmp(got.ev, ref.ev, ref.n * sizeof(*ref.ev)) == 0,
          "stream differs: x %u y %u w %u h %u block %zu fail_at %zu all %d bounce %d: %zu vs %zu events",
          x, y, w, h, bsize, fail_at, fail_all, use_bounce, got.n, ref.n);
    CHECK(!got.bad_ptr, "bad block (x %u y %u w %u h %u)", x, y, w, h);

    size_t total = (size_t)(w / 8) * h;
    if (use_bounce && !fail_at && !fail_all) {
        CHECK(st.blocks == expected_blocks(total, bsize) && st.bytes_single == 0 && !st.block_failed,
              "stats: %zu blocks, %zu single for %zu bytes (block %zu)", st.blocks, st.bytes_single, total, bsize);
    }
    if (!use_bounce) {
        CHECK(st.blocks == 0 && st.bytes_single == total && !st.block_failed, "no-bounce stats");
    }
    if (use_bounce && fail_all && total > 0) {
        CHECK(st.block_failed == 1 && st.blocks == 0 && st.bytes_single == total, "fail_all stats %zu/%zu", st.bytes_single, total);
    }
    free(ref.ev); free(got.ev);
}

static void fill_case(uint8_t value, size_t len, size_t bsize, size_t fail_at, int use_bounce)
{
    rec_t ref = {0}, got = {0};
    f_cmd(&ref, 0x10);
    for (size_t i = 0; i < len; i++) f_byte(&ref, value); /* old loop */

    got.max_block = bsize; got.fail_at_block = fail_at; got.bounce = use_bounce ? bounce_buf : NULL;
    epd_plane_ops_t ops = { &got, f_cmd, f_byte, f_block };
    epd_plane_stats_t st = {99, 99, 99};
    /* the bounce buffer holds garbage from the previous use: the function must fill it */
    if (use_bounce) memset(bounce_buf, 0xA5 ^ value, 4096);
    epd_fill_write(&ops, 0x10, value, len, use_bounce ? bounce_buf : NULL, bsize, &st);
    CHECK(got.n == ref.n && memcmp(got.ev, ref.ev, ref.n * sizeof(*ref.ev)) == 0,
          "fill differs: value %02x len %zu block %zu fail_at %zu bounce %d", value, len, bsize, fail_at, use_bounce);
    CHECK(!got.bad_ptr, "fill bad block");
    if (use_bounce && !fail_at) CHECK(st.blocks == expected_blocks(len, bsize) && st.bytes_single == 0, "fill stats");
    if (!use_bounce) CHECK(st.bytes_single == len && st.blocks == 0, "fill no-bounce stats");
    free(ref.ev); free(got.ev);
}

int main(void)
{
    bounce_buf = malloc(4096);
    unsigned s = 987654321u;
    for (size_t i = 0; i < EPD_ARRAY; i++) { s = s * 1103515245u + 12345u; fb[i] = (uint8_t)(s >> 16); }

    /* hand-picked areas: aligned, not aligned, minimal, full screen, on the edges */
    const uint32_t areas[][4] = { /* x, y, w, h */
        {0, 0, 800, 480},   /* full screen */
        {0, 0, 8, 1},       /* smallest aligned area */
        {0, 0, 1, 1},       /* w < 8: w_bytes = 0, nothing sent */
        {0, 0, 7, 5},       /* same */
        {3, 2, 13, 4},      /* x and w not aligned: x_byte 0, w_bytes 1 */
        {5, 7, 21, 9},      /* w_bytes 2 */
        {792, 0, 8, 480},   /* last column, whole height */
        {0, 479, 800, 1},   /* last row */
        {792, 479, 8, 1},   /* bottom right corner */
        {799, 479, 1, 1},   /* last pixel */
        {400, 100, 96, 1},  /* one row of 12 bytes */
        {8, 8, 784, 464},   /* big, margins */
        {0, 0, 800, 1},     /* a row of 100 bytes */
        {0, 0, 8, 480},     /* a column: 480 rows of 1 byte */
        {16, 40, 320, 200}, /* typical widget */
        {0, 0, 800, 41},    /* 4100 bytes: crosses 4096 by 4 */
        {0, 0, 640, 51},    /* 4080 bytes: a block short */
        {0, 0, 0, 480},     /* w = 0 */
        {0, 0, 800, 0},     /* h = 0 */
    };
    const size_t bsizes[] = {4096, 1000, 100, 99, 7, 1};
    for (size_t a = 0; a < sizeof(areas) / sizeof(*areas); a++)
        for (size_t b = 0; b < sizeof(bsizes) / sizeof(*bsizes); b++) {
            const uint32_t *r = areas[a];
            area_case(r[0], r[1], r[2], r[3], bsizes[b], 0, 0, 1);
            area_case(r[0], r[1], r[2], r[3], bsizes[b], 1, 0, 1);
            area_case(r[0], r[1], r[2], r[3], bsizes[b], 2, 0, 1);
            area_case(r[0], r[1], r[2], r[3], bsizes[b], 0, 1, 1);
        }
    for (size_t a = 0; a < sizeof(areas) / sizeof(*areas); a++)
        area_case(areas[a][0], areas[a][1], areas[a][2], areas[a][3], 4096, 0, 0, 0);

    /* random areas inside the screen (4096-byte blocks, as in the driver) */
    unsigned r = 424242u;
    for (int i = 0; i < 4000; i++) {
        r = r * 1664525u + 1013904223u; uint32_t x = (r >> 8) % 800;
        r = r * 1664525u + 1013904223u; uint32_t y = (r >> 8) % 480;
        r = r * 1664525u + 1013904223u; uint32_t w = (r >> 8) % (800 - x + 1);
        r = r * 1664525u + 1013904223u; uint32_t h = (r >> 8) % (480 - y + 1);
        r = r * 1664525u + 1013904223u; size_t f = (r >> 8) % 4; /* 0 = none, 1..3 = that block refused */
        area_case(x, y, w, h, 4096, f, 0, 1);
    }

    /* fill: the two uses of clear_basemap, and sizes around the block */
    const size_t lens[] = {0, 1, 4095, 4096, 4097, 8192, 47999, 48000};
    for (size_t l = 0; l < sizeof(lens) / sizeof(*lens); l++) {
        fill_case(0xFF, lens[l], 4096, 0, 1);
        fill_case(0x00, lens[l], 4096, 0, 1);
        fill_case(0xFF, lens[l], 4096, 1, 1);
        fill_case(0x00, lens[l], 4096, 5, 1);
        fill_case(0x5A, lens[l], 1000, 0, 1);
        fill_case(0xFF, lens[l], 4096, 0, 0);
    }

    /* the full-screen flush and the clear, as numbers */
    {
        rec_t g = {0}; g.max_block = 4096; g.bounce = bounce_buf;
        epd_plane_stats_t st;
        new_dis_part(&g, 0, 0, fb, 480, 800, bounce_buf, 4096, &st);
        CHECK(st.blocks == 12 && st.bytes_single == 0, "full-screen flush: %zu blocks", st.blocks);
        printf("full-screen partial area: %zu transactions instead of 48000\n", st.blocks);
        free(g.ev);
        rec_t c = {0}; c.max_block = 4096; c.bounce = bounce_buf;
        epd_plane_ops_t ops = { &c, f_cmd, f_byte, f_block };
        epd_plane_stats_t a, b;
        epd_fill_write(&ops, 0x10, 0xFF, EPD_ARRAY, bounce_buf, 4096, &a);
        epd_fill_write(&ops, 0x13, 0x00, EPD_ARRAY, bounce_buf, 4096, &b);
        CHECK(a.blocks == 12 && b.blocks == 12, "clear blocks");
        /* the 2nd plane must not have sent the 0xFF left in the buffer by the 1st */
        size_t ff_in_second = 0, i = 0;
        for (; i < c.n && !(c.ev[i] == (EV_CMD << 8 | 0x13)); i++) ;
        for (i++; i < c.n; i++) if (c.ev[i] != (EV_DATA << 8 | 0x00)) ff_in_second++;
        CHECK(ff_in_second == 0, "second plane of the clear carries %zu wrong bytes", ff_in_second);
        printf("clear basemap: %zu transactions instead of 96000\n", a.blocks + b.blocks);
        free(c.ev);
    }

    printf("%d checks, %d failures\n", checks, failures);
    free(bounce_buf);
    return failures ? 1 : 0;
}
