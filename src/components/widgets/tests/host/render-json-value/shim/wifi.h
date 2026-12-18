#pragma once
#include "freertos/event_groups.h"
#define WIFI_STA_CONNECTED_BIT (1u << 0)
extern EventGroupHandle_t s_wifi_event_group;
