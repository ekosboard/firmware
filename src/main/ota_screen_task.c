/* The screen of the update (design spec 2026-12-03, section 3.9). See include/ota_screen.h.
 *
 * The task polls the OTA session every OTA_POLL_MS (a read of the context, nothing else), so that the upload
 * itself never waits for the e-paper, and acts on what changed:
 *   - a session opens: the progress screen, or "progress unknown" when the total size is 0;
 *   - the percentage crosses a multiple of 10: the bar and the number move, in ONE partial refresh of the
 *     zone x 40 to 760, y 220 to 304 (draw_screen_ota_percent). Never at every block received, and never
 *     two refreshes closer than OTA_MIN_GAP_MS (two partial refreshes about 330 ms apart can leave ghost pixels);
 *   - the image is committed: "Update installed", 100 %, and the reboot route is let through once it is drawn;
 *   - the session ends in failure (the context says why: a commit refused, a write refused, no byte for 60 s,
 *     all given up by the context itself, see ota_session.h): "Update failed", OTA_FAILED_HOLD_MS, then the
 *     screen of the layout is shown again. An abort asked by the client (ota/abort) shows no failure: the screen
 *     of the layout comes back at once.
 * A switch press does not replace the progress or the restart screen (ota_screen_busy(), input_manager_task.c). */

#include "EPD.h"
#include "UI.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ota_context.h"
#include "ota_screen.h"
#include "screen_manager.h"

static const char *TAG = "OTA_SCREEN";

#define OTA_POLL_MS             500
#define OTA_STEP_PERCENT        10
#define OTA_MIN_GAP_MS          2500
#define OTA_FAILED_HOLD_MS      30000

typedef enum {
    OTA_SCREEN_NONE,        /* nothing of ours on the display */
    OTA_SCREEN_PROGRESS,
    OTA_SCREEN_UNKNOWN,
    OTA_SCREEN_RESTART,
    OTA_SCREEN_FAILED,
} ota_screen_state_t;

static volatile ota_screen_state_t s_state = OTA_SCREEN_NONE;
static TaskHandle_t s_task = NULL;

bool ota_screen_busy(void)
{
    ota_screen_state_t st = s_state;
    return st == OTA_SCREEN_PROGRESS || st == OTA_SCREEN_UNKNOWN || st == OTA_SCREEN_RESTART;
}

static int percent_of(const ota_progress_t *p)
{
    if (p->total == 0)
        return -1;
    uint64_t pct = (uint64_t)p->offset * 100 / p->total;
    return pct > 100 ? 100 : (int)pct;
}

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void draw_and_wait(sys_ota_view_t view, int percent)
{
    draw_screen_ota(view, percent);
    epd_wait_flush_complete(pdMS_TO_TICKS(10000));
}

static void ota_screen_task(void *arg)
{
    ota_progress_t p;
    ota_context_get_progress(&p);

    uint32_t failure_seen = p.failure_seq;          /* failures before this task started are not ours */
    uint32_t shown_seq = p.session_seq;             /* the session of the screen (a session already open at the start is not drawn) */
    int      shown_step = -1;                       /* the multiple of 10 the bar was last refreshed at */
    int64_t  last_refresh_ms = 0;
    int64_t  failed_at_ms = 0;

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(OTA_POLL_MS));
        ota_context_get_progress(&p);
        int64_t now = now_ms();

        /* A session ended in failure since the last look */
        if (p.failure_seq != failure_seen)
        {
            failure_seen = p.failure_seq;
            ESP_LOGW(TAG, "update over: %s (session %u)", ota_failure_code(p.last_failure) ? ota_failure_code(p.last_failure) : "?",
                     (unsigned)p.session_seq);

            if (p.last_failure == OTA_FAIL_ABORTED)
            {
                /* The client cancelled: no failure screen. The layout comes back, unless a new session is already
                 * open (the progress screen of that one is drawn below) or nothing of ours was on the display. */
                bool ours = (s_state == OTA_SCREEN_PROGRESS || s_state == OTA_SCREEN_UNKNOWN || s_state == OTA_SCREEN_FAILED);
                s_state = OTA_SCREEN_NONE;
                if (ours && p.phase != OTA_PHASE_WRITING)
                {
                    ESP_LOGI(TAG, "update aborted: the screen of the layout comes back");
                    notify_screen_manager(SCREEN_ACTION_SHOW, get_main_display()->active_screen);
                    continue;
                }
            }
            else
            {
                draw_and_wait(SYS_OTA_FAILED, 0);
                s_state = OTA_SCREEN_FAILED;
                failed_at_ms = now;
                continue;
            }
        }

        switch (p.phase)
        {
            case OTA_PHASE_WRITING:
            {
                ota_screen_state_t st = s_state;
                int pct = percent_of(&p);

                if (st == OTA_SCREEN_PROGRESS)
                {
                    if (pct >= 0)
                    {
                        int step = pct / OTA_STEP_PERCENT;
                        if (step != shown_step && now - last_refresh_ms >= OTA_MIN_GAP_MS)
                        {
                            ESP_LOGI(TAG, "progress %d %%", pct);
                            if (draw_screen_ota_percent(pct))
                                epd_wait_flush_complete(pdMS_TO_TICKS(5000));
                            shown_step = step;
                            last_refresh_ms = now_ms();
                        }
                    }
                    break;
                }
                if (st == OTA_SCREEN_UNKNOWN)
                    break;

                /* Nothing of ours on the display, or the failure screen: a new session opens the progress screen
                 * (a failed session is closed on the board, it cannot receive again). */
                if (p.session_seq != shown_seq)
                {
                    ESP_LOGI(TAG, "update starts: %u of %u bytes", (unsigned)p.offset, (unsigned)p.total);
                    shown_seq = p.session_seq;
                    if (pct < 0)
                    {
                        draw_and_wait(SYS_OTA_UNKNOWN, 0);
                        s_state = OTA_SCREEN_UNKNOWN;
                    }
                    else
                    {
                        draw_and_wait(SYS_OTA_PROGRESS, pct);
                        s_state = OTA_SCREEN_PROGRESS;
                        shown_step = pct / OTA_STEP_PERCENT;
                    }
                    last_refresh_ms = now_ms();
                }
                break;
            }

            case OTA_PHASE_COMMITTED:
                if (s_state != OTA_SCREEN_RESTART)
                {
                    ESP_LOGI(TAG, "update installed: restart screen");
                    shown_seq = p.session_seq;
                    draw_and_wait(SYS_OTA_RESTART, 100);
                    s_state = OTA_SCREEN_RESTART;
                    ota_context_restart_screen_done();
                }
                break;

            case OTA_PHASE_IDLE:
            default:
                if (s_state == OTA_SCREEN_FAILED && now - failed_at_ms >= OTA_FAILED_HOLD_MS)
                {
                    /* The screen of the layout comes back (a full refresh) */
                    ESP_LOGI(TAG, "failure screen over: the screen of the layout comes back");
                    s_state = OTA_SCREEN_NONE;
                    notify_screen_manager(SCREEN_ACTION_SHOW, get_main_display()->active_screen);
                }
                break;
        }
    }
}

void ota_screen_task_start(void)
{
    if (s_task != NULL)
        return;

    /* 6 KB: building a system screen allocates LVGL objects from this task's calls */
    if (xTaskCreate(ota_screen_task, "ota_screen", 6144, NULL, 2, &s_task) != pdPASS)
    {
        s_task = NULL;
        ESP_LOGE(TAG, "task not created: the update has no screen");
    }
}
