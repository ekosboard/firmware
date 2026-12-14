#pragma once
#include "FreeRTOS.h"
typedef void *TaskHandle_t;
static inline unsigned uxTaskGetStackHighWaterMark(TaskHandle_t t) { (void)t; return 1500; }
