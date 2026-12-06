#ifndef STUB_WIDGET_CONFIG_LIST_H
#define STUB_WIDGET_CONFIG_LIST_H
typedef struct widget_config_s widget_config_t;
const char *widget_config_list_get_value(widget_config_t *head, const char *key);
#endif
