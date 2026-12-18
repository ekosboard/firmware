#pragma once
#include "FreeRTOS.h"
typedef struct harness_event_group *EventGroupHandle_t;
EventBits_t xEventGroupGetBits(EventGroupHandle_t g);
