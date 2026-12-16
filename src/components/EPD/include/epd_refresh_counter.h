/**
 * @file epd_refresh_counter.h
 * @brief Counts the partial refreshes of the e-paper since the last full one (pure C, no ESP-IDF call).
 *
 * One state word (an atomic): the number of partial refreshes in the low 31 bits, and in bit 31 a
 * "just cleaned" mark. The display flush only INCREMENTS (epd_refresh_counter_partial); the
 * scheduled update cycle only READS (epd_refresh_counter_due) and asks for the full refresh when the
 * count reaches the limit. Nothing here starts a refresh.
 *
 *  - partial():  a display cycle was finished (the last flush of LVGL). Counts 1, whatever the
 *                number of areas it was sent in. Not counted, and the mark is removed, when it is
 *                the redraw that follows a clear: the panel was just cleaned.
 *  - cleared():  the panel was cleared (a full refresh: white, then black). Count 0, mark set.
 *  - full_done(): the full refresh is over (its redraw was flushed). Count 0, no mark.
 *  - due():      count >= every. Read only.
 */
#ifndef EPD_REFRESH_COUNTER_H
#define EPD_REFRESH_COUNTER_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    _Atomic uint32_t state;
} epd_refresh_counter_t;

void     epd_refresh_counter_init(epd_refresh_counter_t *c);

/** @param count  receives the count after the call (may be NULL). @return true if this cycle was counted. */
bool     epd_refresh_counter_partial(epd_refresh_counter_t *c, uint32_t *count);
void     epd_refresh_counter_cleared(epd_refresh_counter_t *c);
void     epd_refresh_counter_full_done(epd_refresh_counter_t *c);
bool     epd_refresh_counter_due(const epd_refresh_counter_t *c, uint32_t every);
uint32_t epd_refresh_counter_get(const epd_refresh_counter_t *c);

#endif
