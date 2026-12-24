/* Host test of http_body.c (pure C): a body that arrives in pieces, that stalls, that never ends, that comes one byte at a time.
 * The socket is a script of events; the clock moves with them. A reader that never gave up would not return: the script runs
 * out and recv() times out for ever, so the test would hang (run.sh has no timeout of its own: the checks bound the calls). */
#include "http_body.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef enum { EV_DATA, EV_TIMEOUT, EV_CLOSE } ev_kind_t;
typedef struct { ev_kind_t kind; size_t n; int dt_ms; } ev_t;

typedef struct
{
    const ev_t  *ev;
    size_t      count;
    size_t      next;
    size_t      left_of_chunk;      /* bytes of the current DATA event not handed over yet */
    const char  *src;               /* the bytes the client sends, in order */
    size_t      src_pos;
    int64_t     clock_ms;
    long        calls;
    long        calls_after_script; /* recv() calls once the script is over: it must be asked at most HTTP_BODY_TIMEOUTS_MAX times */
} sock_t;

static int fake_recv(void *ctx, char *buf, size_t len)
{
    sock_t *s = ctx;
    s->calls++;
    if (s->left_of_chunk == 0)
    {
        if (s->next >= s->count)
        {
            s->calls_after_script++;
            s->clock_ms += 5000;
            return HTTP_BODY_RECV_TIMEOUT;      /* silence for ever */
        }
        const ev_t *e = &s->ev[s->next++];
        s->clock_ms += e->dt_ms;
        if (e->kind == EV_TIMEOUT)
            return HTTP_BODY_RECV_TIMEOUT;
        if (e->kind == EV_CLOSE)
            return 0;
        s->left_of_chunk = e->n;
    }
    size_t k = s->left_of_chunk < len ? s->left_of_chunk : len;
    memcpy(buf, s->src + s->src_pos, k);
    s->src_pos += k;
    s->left_of_chunk -= k;
    return (int)k;
}

static int64_t fake_now(void *ctx) { return ((sock_t *)ctx)->clock_ms; }

static http_body_result_t run(const ev_t *ev, size_t count, const char *src, size_t want, char *dst, sock_t *out)
{
    sock_t s = { .ev = ev, .count = count, .src = src };
    http_body_result_t r = http_body_read(fake_recv, fake_now, &s, dst, want);
    *out = s;
    return r;
}

/* An independent model of what the result must be for a script */
static http_body_result_t model(const ev_t *ev, size_t count, size_t want)
{
    size_t got = 0, left = 0, next = 0;
    int timeouts = 0;
    int64_t clock = 0;
    while (got < want)
    {
        if (left == 0)
        {
            if (next >= count)
            {
                clock += 5000;
                if (++timeouts >= HTTP_BODY_TIMEOUTS_MAX)
                    return HTTP_BODY_TIMED_OUT;
                if (clock > HTTP_BODY_DEADLINE_MS)
                    return HTTP_BODY_TIMED_OUT;
                continue;
            }
            const ev_t *e = &ev[next++];
            clock += e->dt_ms;
            if (e->kind == EV_CLOSE)
                return HTTP_BODY_BROKEN;
            if (e->kind == EV_TIMEOUT)
            {
                if (++timeouts >= HTTP_BODY_TIMEOUTS_MAX)
                    return HTTP_BODY_TIMED_OUT;
                if (clock > HTTP_BODY_DEADLINE_MS)
                    return HTTP_BODY_TIMED_OUT;
                continue;
            }
            left = e->n;
        }
        size_t k = left < want - got ? left : want - got;
        got += k;
        left -= k;
        timeouts = 0;
        if (got < want && clock > HTTP_BODY_DEADLINE_MS)
            return HTTP_BODY_TIMED_OUT;
    }
    return HTTP_BODY_OK;
}

static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

int main(void)
{
    char src[512];                  /* what the client sends: a pattern that tells every position apart */
    for (size_t i = 0; i < sizeof(src) - 1; i++)
        src[i] = (char)('!' + (i * 7 + i / 90) % 90);
    src[sizeof(src) - 1] = '\0';
    char dst[128];
    sock_t s;

    /* the body comes at once, in pieces, one byte at a time */
    {
        const ev_t whole[] = { { EV_DATA, 62, 1 } };
        memset(dst, 0, sizeof(dst));
        CHECK(run(whole, 1, src, 62, dst, &s) == HTTP_BODY_OK && memcmp(dst, src, 62) == 0, "whole body");
        ev_t bytes[62];
        for (int i = 0; i < 62; i++) bytes[i] = (ev_t){ EV_DATA, 1, 1 };
        memset(dst, 0, sizeof(dst));
        CHECK(run(bytes, 62, src, 62, dst, &s) == HTTP_BODY_OK && memcmp(dst, src, 62) == 0, "one byte at a time");
    }
    /* nothing to read: no call at all */
    CHECK(run(NULL, 0, src, 0, dst, &s) == HTTP_BODY_OK && s.calls == 0, "an empty body is read with no call");

    /* silence from the start, or after a part of the body: HTTP_BODY_TIMEOUTS_MAX asks, then given up */
    {
        CHECK(run(NULL, 0, src, 100, dst, &s) == HTTP_BODY_TIMED_OUT, "silence from the start");
        CHECK(s.calls == HTTP_BODY_TIMEOUTS_MAX, "%ld asks before giving up, expected %d", s.calls, HTTP_BODY_TIMEOUTS_MAX);
        const ev_t part[] = { { EV_DATA, 10, 1 } };
        CHECK(run(part, 1, src, 100, dst, &s) == HTTP_BODY_TIMED_OUT, "10 bytes of 100 then silence");
        CHECK(s.calls_after_script == HTTP_BODY_TIMEOUTS_MAX, "%ld asks after the script, expected %d", s.calls_after_script, HTTP_BODY_TIMEOUTS_MAX);
        CHECK(memcmp(dst, src, 10) == 0, "what came is in the buffer");
    }
    /* timeouts that do not follow each other are not counted together */
    {
        const ev_t gaps[] = { { EV_TIMEOUT, 0, 5000 }, { EV_TIMEOUT, 0, 5000 }, { EV_DATA, 5, 1 }, { EV_TIMEOUT, 0, 5000 }, { EV_TIMEOUT, 0, 5000 }, { EV_DATA, 5, 1 } };
        CHECK(run(gaps, 6, src, 10, dst, &s) == HTTP_BODY_OK && memcmp(dst, src, 10) == 0, "2 timeouts, 5 bytes, 2 timeouts, 5 bytes (20 s)");
        const ev_t three[] = { { EV_DATA, 5, 1 }, { EV_TIMEOUT, 0, 5000 }, { EV_TIMEOUT, 0, 5000 }, { EV_TIMEOUT, 0, 5000 }, { EV_DATA, 5, 1 } };
        CHECK(run(three, 5, src, 10, dst, &s) == HTTP_BODY_TIMED_OUT && s.src_pos == 5, "3 timeouts in a row: given up before the next bytes");
    }
    /* a client that sends one byte every 10 s: never 3 timeouts in a row, given up by the deadline */
    {
        ev_t slow[40];
        for (int i = 0; i < 40; i++) slow[i] = (ev_t){ (i % 3 == 2) ? EV_DATA : EV_TIMEOUT, 1, 5000 };
        CHECK(run(slow, 40, src, 20, dst, &s) == HTTP_BODY_TIMED_OUT, "one byte every 15 s");
        CHECK(s.clock_ms <= HTTP_BODY_DEADLINE_MS + 15000, "it ended at %lld ms", (long long)s.clock_ms);
        CHECK(s.src_pos < 20, "the body was not complete");
        /* the deadline of the whole body is not a deadline of the last byte: a body that is complete in time is OK */
        const ev_t just[] = { { EV_DATA, 10, HTTP_BODY_DEADLINE_MS - 1 }, { EV_DATA, 5, 1 }, { EV_DATA, 5, 0 } };
        CHECK(run(just, 3, src, 20, dst, &s) == HTTP_BODY_OK, "the deadline exactly is not over");
        const ev_t late[] = { { EV_DATA, 10, HTTP_BODY_DEADLINE_MS - 1 }, { EV_DATA, 5, 2 }, { EV_DATA, 5, 0 } };
        CHECK(run(late, 3, src, 20, dst, &s) == HTTP_BODY_TIMED_OUT && s.src_pos == 15, "one millisecond over, the body not complete");
        const ev_t done[] = { { EV_DATA, 20, HTTP_BODY_DEADLINE_MS + 5000 } };
        CHECK(run(done, 1, src, 20, dst, &s) == HTTP_BODY_OK, "a complete body is never refused for the time it took");
    }
    /* the connection closes or breaks */
    {
        const ev_t closed[] = { { EV_DATA, 4, 1 }, { EV_CLOSE, 0, 1 } };
        CHECK(run(closed, 2, src, 10, dst, &s) == HTTP_BODY_BROKEN, "closed in the middle");
        CHECK(run((const ev_t[]){ { EV_CLOSE, 0, 0 } }, 1, src, 1, dst, &s) == HTTP_BODY_BROKEN, "closed at once");
    }
    /* random scripts against the model; recv() is never asked for more than what is missing */
    for (int round = 0; round < 20000; round++)
    {
        ev_t ev[24];
        size_t count = rnd() % 25;
        for (size_t i = 0; i < count; i++)
        {
            uint32_t r = rnd() % 10;
            ev[i].kind = r < 5 ? EV_DATA : (r < 9 ? EV_TIMEOUT : EV_CLOSE);
            ev[i].n = 1 + rnd() % 9;
            ev[i].dt_ms = (ev[i].kind == EV_TIMEOUT) ? 5000 : (int)(rnd() % 3000);
        }
        size_t want = rnd() % 70;
        char buf[128];
        memset(buf, '#', sizeof(buf));
        http_body_result_t got = run(ev, count, src, want, buf, &s);
        http_body_result_t exp = model(ev, count, want);
        CHECK(got == exp, "round %d: result %d, model %d", round, got, exp);
        CHECK(s.calls_after_script <= HTTP_BODY_TIMEOUTS_MAX, "round %d: %ld asks once the script was over", round, s.calls_after_script);
        CHECK(s.src_pos <= want, "round %d: %zu bytes read for a body of %zu", round, s.src_pos, want);
        CHECK(memcmp(buf, src, s.src_pos) == 0, "round %d: the bytes are not the ones sent", round);
        for (size_t i = want; i < sizeof(buf); i++)
            if (buf[i] != '#') { CHECK(0, "round %d: wrote past the body at %zu", round, i); break; }
        if (failures > 10)
            break;
    }

    printf("test_http_body: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
