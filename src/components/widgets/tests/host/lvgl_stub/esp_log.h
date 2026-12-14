#ifndef STUB_ESP_LOG_H
#define STUB_ESP_LOG_H
/* the log is recorded (stub_lvgl.c): a test can look for what must never be in it */
void stub_log(const char *tag, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
const char *stub_log_text(void);
void stub_log_reset(void);
#define ESP_LOGE(tag, ...) stub_log(tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) stub_log(tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) stub_log(tag, __VA_ARGS__)
static inline const char *esp_err_to_name(int e) { (void)e; return "?"; }
#endif
