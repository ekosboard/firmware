#include "ota_context.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "ota_ctx";

/* The flash side of an OTA session. The bookkeeping (open or not, offset, cause of a failure, the 60 s without
 * data after which a session is given up) is ota_session.c, which has no ESP-IDF call and a host test.
 *
 * Every way a session ends in failure goes through fail_locked(): the flash handle is released, the first
 * sector of the partial image is erased so that it can never be taken for an image, and the session is closed,
 * so that a new start is always possible. None of it touches otadata: the boot partition changes only when a
 * commit succeeds, so the running firmware stays the one the bootloader starts (it is the rollback). */
static ota_session_t        s_sess;
static esp_ota_handle_t     s_handle;
static const esp_partition_t *s_update_partition;
static SemaphoreHandle_t    s_lock;
static volatile bool        s_restart_screen_done;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

void ota_context_init(void)
{
    ota_session_init(&s_sess);
    s_handle = 0;
    s_update_partition = NULL;
    s_lock = xSemaphoreCreateMutex();
}

static void _lock(void)   { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void _unlock(void) { xSemaphoreGive(s_lock); }

/* The partial image of an interrupted session is never selected by otadata; erasing its first sector
 * (magic byte and header) also takes it out of any search of the bootloader. Always the INACTIVE slot: it is
 * the one esp_ota_get_next_update_partition() gave at the start. */
static void invalidate_partial_image(void)
{
    if (s_update_partition == NULL)
        return;
    esp_err_t err = esp_partition_erase_range(s_update_partition, 0, s_update_partition->erase_size);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "cannot erase the first sector of %s: %s", s_update_partition->label, esp_err_to_name(err));
}

/* `release_handle`: esp_ota_end() already released it when the commit failed, esp_ota_abort() is needed otherwise. */
static void fail_locked(ota_failure_t why, bool release_handle)
{
    if (!s_sess.in_progress)
        return;
    if (release_handle)
        esp_ota_abort(s_handle);
    invalidate_partial_image();
    ota_session_failed(&s_sess, why);
    ESP_LOGW(TAG, "OTA session over: %s", ota_failure_code(why));
}

/* A session with no byte for 60 s is given up here, whoever looks first (start, write, status, the screen task). */
static void expire_locked(void)
{
    int64_t now = now_ms();
    uint32_t idle = ota_session_idle_ms(&s_sess, now);
    size_t offset = s_sess.offset;

    if (s_sess.in_progress && idle >= OTA_SESSION_STALE_MS)
    {
        ESP_LOGW(TAG, "no data for %u ms, %u bytes had been written: session given up", (unsigned)idle, (unsigned)offset);
        fail_locked(OTA_FAIL_TIMEOUT, true);
    }
}

esp_err_t ota_context_start(size_t total_size, const char *session_id)
{
    _lock();
    expire_locked();

    if (!ota_session_can_start(&s_sess))
    {
        _unlock();
        ESP_LOGW(TAG, "OTA already in progress");
        return ESP_ERR_INVALID_STATE;
    }

    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL)
    {
        _unlock();
        ESP_LOGE(TAG, "No OTA partition found");
        return ESP_FAIL;
    }

    esp_ota_handle_t handle = 0;
    esp_err_t err = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &handle);
    if (err != ESP_OK)
    {
        _unlock();
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        return err;
    }

    s_handle = handle;
    s_update_partition = update_partition;
    ota_session_opened(&s_sess, now_ms(), total_size, session_id);
    s_restart_screen_done = false;

    ESP_LOGI(TAG, "OTA started on partition %s (size=%u)",
             update_partition->label, (unsigned)total_size);

    _unlock();
    return ESP_OK;
}


esp_err_t ota_context_write(size_t offset, const uint8_t *data, size_t len, size_t *written)
{
    if (written)
        *written = 0;

    _lock();
    expire_locked();

    if (!s_sess.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (!ota_session_offset_ok(&s_sess, offset))
    {
        // offset mismatch: caller should resend from correct offset. Nothing was written, the session goes on.
        _unlock();
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_write(s_handle, (const void*)data, len);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
        /* What is in the flash after a refused write is not known (the same chunk cannot be written again over
         * it): the session cannot go on. The client starts again. */
        fail_locked(OTA_FAIL_WRITE_ERROR, true);
        _unlock();
        return err;
    }

    ota_session_wrote(&s_sess, len, now_ms());
    if (written)
        *written = len;

    _unlock();
    return ESP_OK;
}

esp_err_t ota_context_commit(void)
{
    _lock();
    expire_locked();

    if (!s_sess.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = esp_ota_end(s_handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        /* esp_ota_end() releases the handle whether or not the image is valid (IDF 6.0.1,
         * esp_ota_ops.c): the session is over. Leaving it "in progress" would make every later
         * start answer ESP_ERR_INVALID_STATE until the next restart. */
        fail_locked(OTA_FAIL_COMMIT_REFUSED, false);
        _unlock();
        return err;
    }

    // set boot partition to the newly written one
    err = esp_ota_set_boot_partition(s_update_partition);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        /* the handle was released by esp_ota_end() above: the session is over as well */
        fail_locked(OTA_FAIL_COMMIT_REFUSED, false);
        _unlock();
        return err;
    }

    // keep the context info for status until reboot
    ota_session_committed(&s_sess);
    _unlock();
    ESP_LOGI(TAG, "OTA commit success, new partition set: %s", s_update_partition->label);
    return ESP_OK;
}


esp_err_t ota_context_abort(void)
{
    _lock();
    expire_locked();

    if (s_sess.committed && !s_sess.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_sess.in_progress)
    {
        _unlock();
        return ESP_OK;
    }

    fail_locked(OTA_FAIL_ABORTED, true);
    _unlock();
    ESP_LOGI(TAG, "OTA aborted");
    return ESP_OK;
}


void ota_context_get_status(size_t *offset, size_t *total_size, bool *in_progress)
{
    _lock();
    expire_locked();

    if (offset)
        *offset = s_sess.offset;

    if (total_size)
        *total_size = s_sess.total;

    if (in_progress)
        *in_progress = s_sess.in_progress;

    _unlock();
}


const esp_partition_t* ota_context_get_update_partition(void)
{
    const esp_partition_t *p;
    _lock();
    p = s_update_partition;
    _unlock();
    return p;
}



void ota_context_get_progress(ota_progress_t *progress)
{
    _lock();
    expire_locked();
    progress->offset = s_sess.offset;
    progress->total = s_sess.total;
    progress->session_seq = s_sess.session_seq;
    progress->failure_seq = s_sess.failure_seq;
    progress->failure = s_sess.failure;
    progress->last_failure = s_sess.last_failure;
    progress->idle_ms = 0;
    if (s_sess.in_progress)
    {
        progress->phase = OTA_PHASE_WRITING;
        progress->idle_ms = ota_session_idle_ms(&s_sess, now_ms());
    }
    else
    {
        progress->phase = s_sess.committed ? OTA_PHASE_COMMITTED : OTA_PHASE_IDLE;
    }
    _unlock();
}

void ota_context_restart_screen_done(void)
{
    s_restart_screen_done = true;
}

/* Waits (bounded) until the restart screen is on the display, when an image was committed. Nothing to wait for
 * otherwise. */
void ota_context_wait_restart_screen(uint32_t timeout_ms)
{
    if (!s_sess.committed)
        return;

    for (uint32_t waited = 0; !s_restart_screen_done && waited < timeout_ms; waited += 50)
        vTaskDelay(pdMS_TO_TICKS(50));
}
