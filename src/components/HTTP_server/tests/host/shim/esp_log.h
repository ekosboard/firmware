/* Host shim of esp_log.h: the messages are not printed, the arguments are still used so the compiler checks the formats. */
#ifndef SHIM_ESP_LOG_H
#define SHIM_ESP_LOG_H

#include <stdio.h>

#define SHIM_LOG(tag, fmt, ...)     do { (void)(tag); if (0) printf(fmt, ##__VA_ARGS__); } while (0)
#define ESP_LOGE(tag, fmt, ...)     SHIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...)     SHIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...)     SHIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...)     SHIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGV(tag, fmt, ...)     SHIM_LOG(tag, fmt, ##__VA_ARGS__)

#endif
