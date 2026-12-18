/* Host test of epd_plane_write.c: the stream it emits (commands and data bytes, in order) must be
 * the one of the old loop `cmd(c); for (i < len) data_byte(src[i]);`, whatever the block size. */
#include "epd_plane_write.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EV_CMD = 1, EV_DATA = 2 };

typedef struct {
    uint16_t *ev;          /* kind << 8 | value */
    size_t n, cap;
    size_t blocks_seen;
    size_t fail_at_block;  /* 1-based block number that is refused, 0 = never */
    size_t max_block;
    const uint8_t *bounce; /* every block must be read from here, never from the source */
    int bad_ptr;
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
    if (r->fail_at_block && r->blocks_seen == r->fail_at_block) return 1;
    for (size_t i = 0; i < n; i++) push(r, EV_DATA, b[i]);
    return 0;
}

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the old code, as it was */
static void reference(rec_t *r, uint8_t cmd, const uint8_t *src, size_t len)
{
    f_cmd(r, cmd);
    for (size_t i = 0; i < len; i++) f_byte(r, src[i]);
}

static void run_case(size_t len, size_t bsize, size_t fail_at, int use_bounce, size_t src_off)
{
    uint8_t *buf = malloc(len + src_off + 1);
    uint8_t *bounce = use_bounce ? malloc(bsize) : NULL;
    unsigned x = 12345u + (unsigned)len;
    for (size_t i = 0; i < len + src_off + 1; i++) { x = x * 1103515245u + 12345u; buf[i] = (uint8_t)(x >> 16); }
    const uint8_t *src = buf + src_off; /* misaligned sources too */

    rec_t ref = {0}, got = {0};
    reference(&ref, 0x10, src, len);

    got.fail_at_block = fail_at;
    got.max_block = bsize;
    got.bounce = bounce;
    epd_plane_ops_t ops = { &got, f_cmd, f_byte, f_block };
    epd_plane_stats_t st = {99, 99, 99};
    epd_plane_write(&ops, 0x10, src, len, bounce, bsize, &st);

    CHECK(got.n == ref.n && memcmp(got.ev, ref.ev, ref.n * sizeof(*ref.ev)) == 0,
          "stream differs (len %zu, block %zu, fail_at %zu, bounce %d, off %zu): %zu vs %zu events",
          len, bsize, fail_at, use_bounce, src_off, got.n, ref.n);
    CHECK(!got.bad_ptr, "a block did not come from the bounce buffer or was empty/too long (len %zu)", len);

    size_t exp_blocks = 0, exp_single = len;
    if (use_bounce) {
        size_t total_blocks = (len + bsize - 1) / bsize;
        if (fail_at && fail_at <= total_blocks) {
            exp_blocks = fail_at - 1;
            exp_single = len - (fail_at - 1) * bsize;
            CHECK(st.block_failed == 1, "block_failed not set (len %zu fail %zu)", len, fail_at);
        } else {
            exp_blocks = total_blocks;
            exp_single = 0;
            CHECK(st.block_failed == 0, "block_failed set without a refusal");
        }
    } else {
        CHECK(st.block_failed == 0, "block_failed set without a bounce buffer");
    }
    CHECK(st.blocks == exp_blocks, "blocks %zu, expected %zu (len %zu, block %zu)", st.blocks, exp_blocks, len, bsize);
    CHECK(st.bytes_single == exp_single, "single %zu, expected %zu (len %zu)", st.bytes_single, exp_single, len);
    if (use_bounce && !fail_at) {
        CHECK(got.blocks_seen == st.blocks, "transactions %zu != blocks %zu", got.blocks_seen, st.blocks);
    }

    free(ref.ev); free(got.ev); free(buf); free(bounce);
}

int main(void)
{
    const size_t lens[] = {0, 1, 2, 63, 64, 65, 4095, 4096, 4097, 8192, 8193, 47999, 48000};
    const size_t bsizes[] = {1, 7, 64, 1000, 4000, 4096};

    for (size_t l = 0; l < sizeof(lens) / sizeof(*lens); l++)
        for (size_t b = 0; b < sizeof(bsizes) / sizeof(*bsizes); b++) {
            if (bsizes[b] == 1 && lens[l] > 5000) continue; /* keep it quick */
            run_case(lens[l], bsizes[b], 0, 1, 0);
            run_case(lens[l], bsizes[b], 0, 1, 3);
            run_case(lens[l], bsizes[b], 1, 1, 0);
            run_case(lens[l], bsizes[b], 2, 1, 1);
            run_case(lens[l], bsizes[b], 12, 1, 0);
            run_case(lens[l], bsizes[b], 0, 0, 0); /* no bounce buffer: the old loop */
        }

    /* the real case: the framebuffer, both planes, in the order of set_ram_basemap */
    {
        const size_t len = 48000;
        uint8_t *fb = malloc(len), *bounce = malloc(4096);
        for (size_t i = 0; i < len; i++) fb[i] = (uint8_t)(i * 31 + (i >> 8));
        rec_t ref = {0}, got = {0};
        reference(&ref, 0x10, fb, len);
        reference(&ref, 0x13, fb, len);
        got.max_block = 4096; got.bounce = bounce;
        epd_plane_ops_t ops = { &got, f_cmd, f_byte, f_block };
        epd_plane_stats_t a, b;
        epd_plane_write(&ops, 0x10, fb, len, bounce, 4096, &a);
        epd_plane_write(&ops, 0x13, fb, len, bounce, 4096, &b);
        CHECK(got.n == ref.n && memcmp(got.ev, ref.ev, ref.n * sizeof(*ref.ev)) == 0, "two planes differ");
        CHECK(a.blocks == 12 && b.blocks == 12 && a.bytes_single == 0 && b.bytes_single == 0,
              "48000 bytes in blocks of 4096: %zu and %zu blocks", a.blocks, b.blocks);
        printf("48000 bytes x 2 planes: %zu transactions of a block instead of %zu single bytes\n", a.blocks + b.blocks, 2 * len);
        free(ref.ev); free(got.ev); free(fb); free(bounce);
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
