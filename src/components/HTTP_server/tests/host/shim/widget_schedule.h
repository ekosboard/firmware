#ifndef SHIM_WIDGET_SCHEDULE_H
#define SHIM_WIDGET_SCHEDULE_H
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
esp_err_t widget_schedule_parse_time(const char *text, uint16_t *minutes);
void      widget_schedule_format_time(uint16_t minutes, char *buf, size_t len);
#endif
