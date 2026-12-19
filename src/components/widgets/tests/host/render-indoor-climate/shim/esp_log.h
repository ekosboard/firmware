#pragma once
/* every line of the log goes to the harness, which keeps it (a test looks for what must never be in it) */
void harness_log(const char *level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#define ESP_LOGE(tag, ...) harness_log("E", tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) harness_log("W", tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) harness_log("I", tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) do { } while (0)
