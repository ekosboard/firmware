/* Host shim of esp_timer.h: the clock of the body reader. The test defines esp_timer_get_time() (a virtual clock that moves 5 s
 * at every timeout of the fake socket, like recv_wait_timeout does). */
#ifndef SHIM_ESP_TIMER_H
#define SHIM_ESP_TIMER_H

#include <stdint.h>

int64_t esp_timer_get_time(void);

#endif
