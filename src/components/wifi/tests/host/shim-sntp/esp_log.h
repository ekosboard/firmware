#ifndef SHIM_SNTP_ESP_LOG_H
#define SHIM_SNTP_ESP_LOG_H
/* Logs are kept for the test to read: level, then the formatted text. */
#include <stdio.h>
void shim_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#define ESP_LOGI(tag, ...) shim_log('I', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) shim_log('W', tag, __VA_ARGS__)
#define ESP_LOGE(tag, ...) shim_log('E', tag, __VA_ARGS__)
#endif
