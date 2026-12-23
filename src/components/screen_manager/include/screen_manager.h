#ifndef SCREEN_MANAGER_H
#define SCREEN_MANAGER_H

// Bit masks for screen actions
#include <stdbool.h>
#include <stdint.h>
#define SCREEN_ID_MASK          0x000000FF
#define SCREEN_ACTION_MASK      0x0000FF00

// Action value
#define SCREEN_ACTION_NONE                   0x00
#define SCREEN_ACTION_CLEAR                  0x01
#define SCREEN_ACTION_CLEAR_DRIVER           0x02
#define SCREEN_ACTION_DRAW                   0x04
#define SCREEN_ACTION_SWITCH                 0x08
#define SCREEN_ACTION_FORCE_REFRESH          0x10
#define SCREEN_ACTION_SHOW                   0x20   /* put the screen on the display if another one is there, then a full refresh */


// Composite actions
#define SCREEN_ACTION_CLEAR_ONLY            (SCREEN_ACTION_CLEAR)
#define SCREEN_ACTION_CLEAR_WITH_DRIVER     (SCREEN_ACTION_CLEAR | SCREEN_ACTION_CLEAR_DRIVER)
#define SCREEN_ACTION_DRAW_ONLY             (SCREEN_ACTION_DRAW)
#define SCREEN_ACTION_DRAW_WITH_DRIVER      (SCREEN_ACTION_DRAW | SCREEN_ACTION_CLEAR_DRIVER)
//#define SCREEN_ACTION_DRAW_FORCE_REFRESH    (SCREEN_ACTION_DRAW | SCREEN_ACTION_FORCE_REFRESH)
#define SCREEN_ACTION_SWITCH_ONLY           (SCREEN_ACTION_SWITCH)
#define SCREEN_ACTION_SWITCH_AND_CLEAR      (SCREEN_ACTION_SWITCH | SCREEN_ACTION_CLEAR)
//#define SCREEN_ACTION_SWITCH_FORCE_REFRESH  (SCREEN_ACTION_SWITCH | SCREEN_ACTION_FORCE_REFRESH)
#define SCREEN_ACTION_REFRESH               (SCREEN_ACTION_FORCE_REFRESH)
#define SCREEN_ACTION_REFRESH_AND_CLEAR     (SCREEN_ACTION_FORCE_REFRESH | SCREEN_ACTION_CLEAR)



#ifdef __cplusplus
extern "C" {
#endif

    void        screen_manager_task(void *pvParameters);
    void        notify_screen_manager(uint8_t action, uint8_t screen_id);

    /** Waits at most timeout_ms until every request made with notify_screen_manager() has been served.
     *  @return true when the task is idle, false on the timeout. */
    bool        screen_manager_wait_idle(uint32_t timeout_ms);

    /* True when nothing waits and nothing is being served (the e-paper is not being refreshed on its behalf). No wait, no log. */
    bool        screen_manager_is_idle(void);

#ifdef __cplusplus
}
#endif
#endif
