#pragma once
/* The one function of HTTPS_request.h that the source of stock_chart uses; the test stands a script in for it. */
#include "esp_err.h"
esp_err_t https_get_dyn(const char *url, char **out_buf, int *out_status, int *out_len);
