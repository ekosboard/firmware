#include "clock_source_core.h"

#define CLOCK_STATE_MAGIC   0x434c4b31u     /* "CLK1" */

/* FNV-1a over the fields, one by one: no padding is read. */
static uint32_t fnv_step(uint32_t h, uint32_t v)
{
    for (int i = 0; i < 4; i++)
    {
        h ^= (v >> (8 * i)) & 0xffu;
        h *= 16777619u;
    }
    return h;
}

static uint32_t state_check(const clock_state_t *st)
{
    uint32_t h = 2166136261u;
    h = fnv_step(h, st->magic);
    h = fnv_step(h, st->source);
    h = fnv_step(h, (uint32_t)((uint64_t)st->set_epoch & 0xffffffffu));
    h = fnv_step(h, (uint32_t)((uint64_t)st->set_epoch >> 32));
    return h;
}

void clock_state_seal(clock_state_t *st, clock_source_t source, int64_t set_epoch)
{
    st->magic = CLOCK_STATE_MAGIC;
    st->source = (uint32_t)source;
    st->set_epoch = set_epoch;
    st->check = state_check(st);
}

bool clock_state_valid(const clock_state_t *st)
{
    if (st == NULL || st->magic != CLOCK_STATE_MAGIC)
        return false;
    if (st->source != (uint32_t)CLOCK_SOURCE_SNTP && st->source != (uint32_t)CLOCK_SOURCE_APP)
        return false;
    /* A time the clock could have been set to: also keeps the subtraction of clock_view() from overflowing. */
    if (st->set_epoch < CLOCK_VALID_MIN_S || st->set_epoch >= CLOCK_EPOCH_MAX)
        return false;
    return st->check == state_check(st);
}

clock_view_t clock_view(bool clock_valid, const clock_state_t *st, int64_t now_epoch)
{
    clock_view_t v = { CLOCK_SOURCE_NONE, false, 0 };
    if (!clock_valid)
        return v;

    if (!clock_state_valid(st))
    {
        v.source = CLOCK_SOURCE_SNTP;
        return v;
    }

    v.source = (clock_source_t)st->source;
    v.has_age = true;
    /* A clock moved back (nothing in the firmware does it) reads 0, not a negative age. */
    v.age_s = (now_epoch > st->set_epoch) ? now_epoch - st->set_epoch : 0;
    return v;
}

bool clock_epoch_in_range(double epoch)
{
    /* A NaN fails both comparisons. */
    return epoch >= (double)CLOCK_EPOCH_MIN && epoch < (double)CLOCK_EPOCH_MAX;
}

clock_set_decision_t clock_decide_app_set(const clock_view_t *now, double epoch)
{
    if (!clock_epoch_in_range(epoch))
        return CLOCK_SET_OUT_OF_RANGE;
    if (now->source == CLOCK_SOURCE_SNTP && now->has_age && now->age_s < CLOCK_SNTP_GUARD_S)
        return CLOCK_SET_IGNORED_SNTP_RECENT;
    return CLOCK_SET_APPLY;
}

const char *clock_source_name(clock_source_t source)
{
    switch (source)
    {
        case CLOCK_SOURCE_SNTP: return "sntp";
        case CLOCK_SOURCE_APP:  return "app";
        case CLOCK_SOURCE_NONE:
        default:                return "none";
    }
}
