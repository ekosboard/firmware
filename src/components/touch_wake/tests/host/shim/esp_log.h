/* Host stand-in for esp_log.h: the lines are counted, never printed, so that the test can say what was logged. */
#ifndef SHIM_ESP_LOG_H
#define SHIM_ESP_LOG_H
extern int shim_log_warnings;
#define ESP_LOGI(tag, ...)  ((void)(tag))
#define ESP_LOGW(tag, ...)  ((void)(tag), shim_log_warnings++)
#define ESP_LOGE(tag, ...)  ((void)(tag), shim_log_warnings++)
#endif
