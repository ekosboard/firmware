#ifndef CLOCK_SOURCE_H
#define CLOCK_SOURCE_H

/* The clock of the board and where its time comes from (fw#68). The rule is in clock_source_core.h (tested on the host);
 * this file holds what needs ESP-IDF: the clock (gettimeofday, settimeofday), the lock between the tasks that read or set
 * it (the HTTP task, the system event task that runs SNTP, the power manager), and the RTC memory that keeps the source
 * across a restart and a light sleep. */

#include "clock_source_core.h"
#include "esp_err.h"
#include <sys/time.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* What the board says about its clock now. `epoch_s` and `epoch_ms` are the clock itself, valid when source is not NONE. */
    typedef struct
    {
        clock_source_t source;
        bool           has_age;
        int64_t        age_s;
        int64_t        epoch_s;
        int32_t        epoch_ms;
    } clock_info_t;

    /* Creates the lock. First thing in app_main(), before any task that reads the clock; calling it again does nothing. */
    void clock_source_init(void);

    /* The time-sync callback of esp_netif_sntp (esp_sntp_config_t.sync_cb): the clock was just set by SNTP. Called from the
     * tcpip task, after settimeofday(), on every success, including a late one that nobody waits for. */
    void clock_source_note_sntp(struct timeval *tv);

    /* Reads the clock and its source. */
    void clock_source_get(clock_info_t *out);

    /* Gives the clock a time (POST /api/system/config/time). `decision` is what the rule decided; the clock is set only for
     * CLOCK_SET_APPLY. `after`, when not NULL, is what the board says once the request is done (also when it was not applied).
     * ESP_OK, or the error of settimeofday() (the clock is then unchanged). */
    esp_err_t clock_source_set_from_app(double epoch, clock_set_decision_t *decision, clock_info_t *after);

    /* Called after the clock was set by the app, outside the lock, from the task of the request: the widgets that show a
     * time are redrawn. NULL removes it. */
    typedef void (*clock_changed_cb_t)(void);
    void clock_source_set_changed_cb(clock_changed_cb_t cb);

    /* One INFO line, "CLOCK: epoch=<s.ms|-> source=<none|sntp|app> age_s=<n|-> (<why>)": the power manager writes it at
     * each wake-up, so that the permanent serial log shows how the clock drifts and where it comes from. */
    void clock_source_log(const char *why);

#ifdef __cplusplus
}
#endif

#endif
