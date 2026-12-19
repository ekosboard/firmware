#ifndef BOARD_RESET_H
#define BOARD_RESET_H

/* The two resets a user can ask for with the two-button gesture (input_chord.h), without ESP-IDF.
 *
 *   BOARD_RESET_NETWORK (5 s)   "network and access": the Wi-Fi network is forgotten (the SSID and the password,
 *                               and the copy the Wi-Fi driver keeps), the board goes back to "not configured"
 *                               (network_status -1: it opens its setup access point by itself at the next
 *                               start, like a first boot) and the authentication goes back to DISABLED with a
 *                               new token. Kept: widgets, screens, schedule, device name, timezone, time format, the session display, and the password of the
 *                               setup access point (a phone that already joined this board keeps working).
 *   BOARD_RESET_FACTORY (15 s)  everything above, plus what the user owns: widget instances, screen lists,
 *                               schedule, active screen, device name and host name (back to "EKOS" and
 *                               "ekos.local", what the firmware uses when none is stored), the timezone (back to
 *                               Europe/Paris, the default), the time format (back to 24h), how a configuration session is shown (back to "screen",
 *                               the default; the network reset keeps it) and the password of the setup access point
 *                               (a new one is drawn the next time it opens).
 *   Never touched by either: device_info/serial (written at production, "EK-nnnn"), the firmware version, the
 *   widget templates (derived from the image), the Wi-Fi calibration data of the chip, the "ektest" namespace
 *   of the production test firmware.
 *
 * How it stays safe against a power cut. Nothing is erased by the code that runs when the user confirms: it
 * only writes a MARKER in the NVS (board_reset_gate()) and restarts the board. The erase is done by
 * board_reset_resume_pending(), the first thing app_main() does, before any task can read the old state, and
 * the marker is cleared only when every step has succeeded. Whatever instant the power goes at, either the
 * marker is not there (nothing happened) or it is (the next boot finishes the job; every step can be redone).
 * The first step puts the board back in "not configured" state, so even a reset that cannot finish leaves a
 * board that boots and opens its setup access point. */

#include "esp_err.h"

typedef enum {
    BOARD_RESET_NONE = 0,
    BOARD_RESET_NETWORK = 1,
    BOARD_RESET_FACTORY = 2,
} board_reset_level_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Called first thing by app_main() (after the LittleFS mount, before any task is created): finishes a
     * reset whose marker is set, then clears the marker. Does nothing at a normal boot. */
    void        board_reset_resume_pending(void);

    /* Writes the marker (the gate). An error means nothing was changed. */
    esp_err_t   board_reset_gate(board_reset_level_t level);

    /* Restarts the board (validates a freshly installed image first, as the reboot of the API does). */
    void        board_reset_restart(void);

#ifdef __cplusplus
}
#endif

#endif
