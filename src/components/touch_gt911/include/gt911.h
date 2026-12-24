#ifndef GT911_H
#define GT911_H

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_types.h"
#include "esp_err.h"
#include "portmacro.h"
#include "soc/gpio_num.h"


#define GT911_I2C_ADDR      0x5D
#define GT911_SCL_PIN       GPIO_NUM_14
#define GT911_SDA_PIN       GPIO_NUM_21
#define GT911_RESET_PIN     GPIO_NUM_45
#define GT911_INT_PIN       GPIO_NUM_48

#define GT911_MAX_POINTS    5


typedef struct gt911_s {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    gpio_num_t rst_pin;
    gpio_num_t int_pin;
    portMUX_TYPE lock;
    struct {
        uint8_t points;
        struct {
            uint16_t x;
            uint16_t y;
            uint16_t strength;
        } coords[GT911_MAX_POINTS];
    } data;
} gt911_t;

/* What the controller said at a wake-up (gt911_peek()). */
typedef struct {
    bool     read_ok;       /* the read of 0x814E worked */
    uint8_t  status;        /* 0x814E as read: bit 7 data ready, bit 6 large-area touch, bits 3..0 number of points */
    uint16_t size;          /* size of the first point when the data was ready, else 0 */
} gt911_peek_t;

/* gt911_wait_rest(): reads in a row (10 ms apart) with no point and INT high before the finger is taken as up */
#define GT911_REST_QUIET_POLLS 5

typedef enum {
    GT911_ARM_OK = 0,       /* INT is at rest (high) and is a light-sleep wake source (low level) */
    GT911_ARM_INT_ACTIVE,   /* INT stayed active for 300 ms: a touch that goes on. Nothing is armed. */
    GT911_ARM_BUS_ERROR,    /* the controller did not answer (or is not there). Nothing is armed. */
} gt911_arm_t;

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Initialize the GT911 touch controller.
     *
     * This function configures the GT911 device, performs a reset sequence,
     * initializes the I2C communication, and prepares the internal context
     * for subsequent data reads.
     *
     * @param[in] bus Handle to the initialized I2C master bus.
     * @return
     *  - ESP_OK on success
     *  - ESP_FAIL if initialization fails
     *  - ESP_ERR_INVALID_ARG if the bus handle is invalid
     */
    esp_err_t   gt911_init(i2c_master_bus_handle_t bus);

    /**
     * @brief Read touch data from the GT911 device.
     *
     * This function reads the latest touch points from the GT911 controller
     * over I2C and updates the internal data structure (`gt911_t`).
     * Access to the shared data is protected by a spinlock to prevent
     * concurrent read/write collisions.
     *
     * @param[in,out] gt911 Pointer to the GT911 context.
     * @return
     *  - ESP_OK on success
     *  - ESP_FAIL if I2C read or data decoding fails
     */
    esp_err_t   gt911_read_touch_data(gt911_t *gt911);

    /**
     * @brief Put the GT911 device into sleep mode.
     *
     * Sends the GT911 sleep command over I2C to reduce power consumption.
     * The device will stop generating interrupts until it is explicitly
     * woken up using `gt911_exit_sleep()`. Does nothing when it sleeps already.
     * The first call takes about 150 ms: INT is held low 50 ms before the command and 100 ms after it
     * (the controller wakes again if INT rises less than 58 ms after the command, datasheet), so a
     * light sleep may start as soon as it returns. A failed write is tried again by the next call.
     *
     * @param[in] gt911 Pointer to the GT911 context.
     * @return ESP_OK on success, or an I2C error code otherwise.
     */
    esp_err_t   gt911_enter_sleep(gt911_t *gt911);

    /**
     * @brief Wake up the GT911 device from sleep mode.
     *
     * Toggles the INT line as required by the GT911 wake-up sequence.
     * This function should be called after the ESP32 exits light sleep
     * or before reinitializing touch readings. A controller that is awake
     * (the touch wake-up kept it so) is not reset: it only gets its touch
     * interrupt back.
     *
     * @param[in] gt911 Pointer to the GT911 context.
     * @return ESP_OK on success.
     */
    esp_err_t   gt911_exit_sleep(gt911_t *gt911);

    /**
     * @brief Get a pointer to the internal GT911 context.
     *
     * Provides access to the internal static instance of the GT911 driver.
     * This allows other modules (e.g., LVGL input driver) to read the latest
     * touch data without maintaining their own copy.
     *
     * @return Pointer to the internal GT911 context (`gt911_t *`).
     */
    gt911_t     *gt911_get(void);

    /* ---- Touch wake-up (CONFIG_EKOS_TOUCH_WAKE). The controller stays awake in its low-power scan (Green, about 5 mA measured), INT (GPIO48,
     * active LOW) is a wake source of the light sleep. Every call below can be made twice: only what is not done yet is done. ---- */

    /* Reads 0x814E (and the first point when the data is ready) and clears the flag so that INT goes back to rest. */
    esp_err_t   gt911_peek(gt911_t *gt911, gt911_peek_t *out);

    /* The level of INT now: 1 at rest, 0 while the controller reports a touch. */
    int         gt911_int_level(const gt911_t *gt911);

    /* True between gt911_enter_sleep() and the reset that wakes the controller. */
    bool        gt911_is_asleep(void);

    /* Makes the controller listen for the next light sleep: wakes it if it sleeps (a reset), clears the flag until INT is at rest (300 ms at the
     * most), then arms GPIO48 as a low-level wake source with a weak pull-up. The GPIO interrupt of the touch task is off from here. */
    gt911_arm_t gt911_wake_arm(gt911_t *gt911);

    /* Takes the wake source away (after any wake-up, or before the controller is put to sleep). The controller stays awake. */
    void        gt911_wake_disarm(gt911_t *gt911);

    /* Leaves the controller as it is (awake or asleep) and stops reading touches: the board is awake for a cycle. A session that wants the
     * touch panel calls gt911_exit_sleep(). */
    void        gt911_hold(gt911_t *gt911);

    /* ---- Touch window (lot 3) ---- */

    /* How many reads of the touch task found at least one point since the start (it moves while a finger is down: a poll that sees it change
     * knows the screen was touched since its last look). Wraps; compare for inequality only. */
    uint32_t    gt911_touch_count(void);

    /* Reads and clears the status until the controller has reported no point and INT has been at rest (high) for GT911_REST_QUIET_POLLS reads in
     * a row (10 ms apart), at most `timeout_ms`. True: the finger is up (not measured on the board: a controller in Green mode reports less often).
     * False: it is still down, or the bus failed. The window waits for it before
     * it gives the touch panel back, so that the touch that woke the board (its finger may still be down while the display is restored) is not
     * taken as a press of the screen that has just come up. */
    bool        gt911_wait_rest(gt911_t *gt911, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif
