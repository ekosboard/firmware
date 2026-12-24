#ifndef SHIM_SNTP_FILESYSTEM_INTERFACE_H
#define SHIM_SNTP_FILESYSTEM_INTERFACE_H
#include <stdint.h>
#include "esp_err.h"
esp_err_t nvs_setup_state_write_timestamp(int64_t timestamp);
#endif
