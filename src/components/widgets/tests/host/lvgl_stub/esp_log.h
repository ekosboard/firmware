#ifndef STUB_ESP_LOG_H
#define STUB_ESP_LOG_H
#define ESP_LOGE(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_LOGI(tag, ...) ((void)(tag))
static inline const char *esp_err_to_name(int e) { (void)e; return "?"; }
#endif
