#ifndef OTA_CONTEXT_H
#define OTA_CONTEXT_H

#include <stdbool.h>
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_ota_ops.h"
#include "ota_session.h"

#ifdef __cplusplus
extern "C" {
#endif


    void        ota_context_init(void);
    esp_err_t   ota_context_start(size_t total_size, const char *session_id);
    esp_err_t   ota_context_write(size_t offset, const uint8_t *data, size_t len, size_t *written);
    esp_err_t   ota_context_commit(void);
    /* Cancels the open session (POST ota/abort): the handle is released, the partial image is made unbootable,
     * the failure is OTA_FAIL_ABORTED. ESP_OK too when no session is open (nothing changes). ESP_ERR_INVALID_STATE
     * once the image is committed: the boot partition is set, only the restart is left. */
    esp_err_t   ota_context_abort(void);
    void        ota_context_get_status(size_t *offset, size_t *total_size, bool *in_progress);


    const esp_partition_t* ota_context_get_update_partition(void);

    /* What the screen of the update (main/ota_screen_task.c) needs, in one consistent reading. */
    typedef enum {
        OTA_PHASE_IDLE,         /* no session */
        OTA_PHASE_WRITING,      /* a session is open: start received, image being written */
        OTA_PHASE_COMMITTED,    /* the image is installed and the boot partition set: the restart is next */
    } ota_phase_t;

    typedef struct {
        ota_phase_t phase;
        size_t      offset;         /* bytes written so far */
        size_t      total;          /* 0 if unknown */
        uint32_t    idle_ms;        /* WRITING: time since the start or the last byte written */
        uint32_t    session_seq;    /* incremented at every start accepted */
        uint32_t    failure_seq;    /* incremented every time a session ends in failure */
        ota_failure_t failure;      /* cause of the last failure, cleared by the next start accepted (ota/status) */
        ota_failure_t last_failure; /* cause of the last failure, never cleared: for failure_seq changes the screen sees late */
    } ota_progress_t;

    void        ota_context_get_progress(ota_progress_t *progress);

    /* The restart screen is on the display: the reboot route may restart now. The reboot route waits for it
     * (ota_context_wait_restart_screen) so that the screen is not cut in the middle of its refresh. */
    void        ota_context_restart_screen_done(void);
    void        ota_context_wait_restart_screen(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
#endif
