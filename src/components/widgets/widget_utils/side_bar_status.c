#include "side_bar_status.h"

#include <stddef.h>

/* Written by the state and power tasks, read by the LVGL task: a bool is read or written in one access, and nothing
 * here depends on the order of two flags. */
static volatile bool s_config;
static volatile bool s_sync_failed;
static volatile side_bar_status_listener_t s_listener;

void side_bar_status_set_config(bool active)
{
    s_config = active;
}

bool side_bar_status_config(void)
{
    return s_config;
}

void side_bar_status_set_sync_failed(bool failed)
{
    s_sync_failed = failed;
}

bool side_bar_status_sync_failed(void)
{
    return s_sync_failed;
}

void side_bar_status_set_listener(side_bar_status_listener_t listener)
{
    s_listener = listener;
}

void side_bar_status_refresh(void)
{
    side_bar_status_listener_t listener = s_listener;

    if (listener != NULL)
        listener();
}
