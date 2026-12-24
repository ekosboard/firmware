#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "gt911.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <string.h>
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "hal/gpio_types.h"
#include "i2c_manager.h"

#ifdef CONFIG_USE_GT911

static const char *TAG = "GT911";

static void         gt911_task(void *arg);
static void         gt911_timer_callback(void *arg);
static esp_err_t    gt911_hw_reset(gt911_t *dev);
static esp_err_t    gt911_read_cfg(gt911_t *dev);
static esp_err_t    gt911_i2c_write(gt911_t *dev, uint16_t reg, const uint8_t *data, size_t len);
static esp_err_t    gt911_i2c_read(gt911_t *dev, uint16_t reg, uint8_t *data, size_t len);
static esp_err_t    gt911_reset(gt911_t *gt911);
static void         gt911_isr_on(gt911_t *gt911);

static gt911_t              gt911_ctx;
static esp_timer_handle_t   gt911_timer;
static TaskHandle_t         gt911_task_handle;

/* What the host has done to the controller, so that the calls below can be made twice (touch wake-up, lot 2). Only the power manager and the
 * state handlers touch them, one after the other (the power manager posts CONFIG_BEGIN_ISR after it has disarmed, and sleeps again only
 * when the session is over): no lock. */
static bool s_asleep;           /* gt911_enter_sleep() left the pins as a sleeping controller wants them and no reset has woken the controller since */
static bool s_sleep_sent;       /* ... and 0x05 was written and INT was held low for GT911_SLEEP_GUARD_MS after it: the controller really sleeps */
static bool s_wake_armed;       /* INT (GPIO48) is a light-sleep wake source (gt911_wake_arm()) */
static volatile uint32_t s_touch_count;     /* reads that found a point (gt911_touch_count()); written by the touch task only */

#define GT911_ARM_DRAIN_US      300000      /* how long INT may stay active (a finger down) before the arming is given up */

/* GT911 datasheet (and Linux goodix.c: "the interval between sending screen-off command and wake-up should be longer than 58 ms. To avoid waking up
 * sooner, delay 58ms here"): a rise of INT less than 58 ms after the 0x05 command wakes the controller, which then stays in Normal/Green mode
 * (about 5 mA). The light sleep isolates INT (output off, no pull) within a millisecond of esp_light_sleep_start(), and the touch wake-up puts the
 * controller to sleep right before it (touch_wake_sleep_begin()), so INT is kept low here for the whole interval. 100 ms: the tick is 1 ms. */
#define GT911_SLEEP_GUARD_MS    100

/* Registers */
#define GT911_REG_STATUS       0x814E
#define GT911_REG_PRODUCT_ID   0x8140
#define GT911_REG_CONFIG_VER   0x8047
#define GT911_REG_STATUS       0x814E
#define GT911_REG_POINTS_START 0x814F
#define GT911_REG_SLEEP        0x8040


gt911_t *gt911_get(void)
{
    return &gt911_ctx;
}


esp_err_t gt911_init(i2c_master_bus_handle_t bus)
{
    gt911_ctx.bus = bus;
    gt911_ctx.rst_pin = GT911_RESET_PIN;
    gt911_ctx.int_pin = GT911_INT_PIN;
    gt911_ctx.lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = GT911_I2C_ADDR,
        .scl_speed_hz = 100000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &gt911_ctx.dev), TAG, "Failed to add GT911 to bus");

    xTaskCreate(gt911_task, "gt911_task", 4096, NULL, 5, &gt911_task_handle);

    const esp_timer_create_args_t timer_args = {
        .callback = gt911_timer_callback,
        .name = "gt911_timer",
    };
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer_args, &gt911_timer), TAG, "Failed to create ISR timer");

    ESP_RETURN_ON_ERROR(gt911_hw_reset(&gt911_ctx), TAG, "Failed to reset GT911");
    return ESP_OK;
}


/**
 * @brief  Timer callback — appelé 10 ms après une interruption
 */
static void gt911_timer_callback(void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    vTaskNotifyGiveFromISR(gt911_task_handle, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}


/**
 * @brief  ISR GPIO of GT911
 */
static void IRAM_ATTR gt911_isr_handler(void *arg)
{
    esp_timer_stop(gt911_timer);
    esp_timer_start_once(gt911_timer, 10 * 1000); // µs
}


/**
 * @brief  Task principale de lecture GT911
 */
static void gt911_task(void *arg)
{
    while (42)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        gt911_read_touch_data(&gt911_ctx);
    }
}

/**
 * @brief  Reset sequence (datasheet compliant)
 */
static esp_err_t gt911_hw_reset(gt911_t *gt911)
{
    esp_err_t ret = ESP_OK;

    /* Prepare pin for controller reset */
    if (gt911->rst_pin != GPIO_NUM_NC)
    {
        const gpio_config_t rst_gpio_config = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = BIT64(gt911->rst_pin)
        };
        ret = gpio_config(&rst_gpio_config);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "GPIO config failed");
    }

    /* Prepare pin for touch controller int */
    if (gt911->rst_pin != GPIO_NUM_NC && gt911->int_pin != GPIO_NUM_NC)
    {
        const gpio_config_t int_gpio_config = {
            .mode = GPIO_MODE_OUTPUT,
            .intr_type = GPIO_INTR_DISABLE,
            .pull_down_en = 0,
            .pull_up_en = 1,
            .pin_bit_mask = BIT64(gt911->int_pin),
        };
        ret = gpio_config(&int_gpio_config);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "GPIO config failed");

        gpio_set_level(gt911->rst_pin, 0);
        gpio_set_level(gt911->int_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(10));

        /* Select I2C addr */
        gpio_set_level(gt911->int_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(1));

        gpio_set_level(gt911->rst_pin, 1);
        vTaskDelay(pdMS_TO_TICKS(60));
    } 
    else 
    {
        ESP_LOGW(TAG, "Unable to initialize the I2C address");
        ret = gt911_reset(&gt911_ctx);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "GT911 reset failed");
    }

    /* ESP_SLEEP_GPIO_RESET_WORKAROUND=y (src/sdkconfig) isolates every pin in light sleep (output off, no pull): RST would float, and the
     * datasheet wants an external 10 k pull-up on /RSTB that the main board does not have (netlist). On the desk board it was seen to stay
     * high anyway (logic analyser, lot 0), which may be the panel's cable: keep the pad as it is awake (output, high) so that it does not
     * depend on it. */
    if (gt911->rst_pin != GPIO_NUM_NC)
        gpio_sleep_sel_dis(gt911->rst_pin);

    /* Prepare pin for touch interrupt */
    if (gt911->int_pin != GPIO_NUM_NC)
    {
        const gpio_config_t int_gpio_config = {
            .mode = GPIO_MODE_INPUT,
            .intr_type = GPIO_INTR_POSEDGE,
            .pin_bit_mask = BIT64(gt911->int_pin)
        };
        ret = gpio_config(&int_gpio_config);
        ESP_GOTO_ON_ERROR(ret, err, TAG, "GPIO config failed");

        ESP_ERROR_CHECK(gpio_isr_handler_add(gt911->int_pin, gt911_isr_handler, NULL));
        ESP_LOGI(TAG, "GT911 interrupt configured on GPIO %d", gt911->int_pin);
    }

    /* Read status and config info */
    ret = gt911_read_cfg(gt911);
    ESP_GOTO_ON_ERROR(ret, err, TAG, "GT911 init failed");

err:
    if (ret != ESP_OK)
        ESP_LOGE(TAG, "Error (0x%x)! Touch controller GT911 initialization failed!", ret);

    return ret;
}


esp_err_t gt911_enter_sleep(gt911_t *gt911)
{
    uint8_t cmd = 0x05;

    if (s_asleep && s_sleep_sent)
        return ESP_OK;
    if (!s_asleep)
    {
        gt911_wake_disarm(gt911);
        gpio_isr_handler_remove(gt911->int_pin);
        const gpio_config_t int_gpio_config = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = BIT64(gt911->int_pin)
        };
        gpio_config(&int_gpio_config);

        gpio_set_level(gt911->int_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(50));

        /* From here the host has left the pins as a sleeping controller wants them, whatever the write says: the next exit resets it */
        s_asleep = true;
    }

    /* s_asleep without s_sleep_sent: an earlier write failed and the controller may still be awake; INT is still low, only the write is tried again */
    const esp_err_t err = gt911_i2c_write(gt911, GT911_REG_SLEEP, &cmd, sizeof(cmd));
    if (err != ESP_OK)
        return err;

    /* INT stays an output, low, until the controller has had GT911_SLEEP_GUARD_MS to go to sleep: the caller may start a light sleep at once,
     * which lets INT float (see GT911_SLEEP_GUARD_MS) */
    vTaskDelay(pdMS_TO_TICKS(GT911_SLEEP_GUARD_MS));
    s_sleep_sent = true;
    return ESP_OK;
}


esp_err_t gt911_exit_sleep(gt911_t *gt911)
{
    if (!s_asleep)
    {
        /* Awake already (the touch wake-up kept it so): no reset, which would make it recalibrate; only the touch task is given its interrupt back */
        gt911_isr_on(gt911);
        return ESP_OK;
    }
    esp_err_t err = gt911_hw_reset(gt911);
    s_asleep = false;
    s_sleep_sent = false;
    return err;
}


esp_err_t gt911_read_touch_data(gt911_t *dev)
{
    esp_err_t err;
    uint8_t status = 0;
    uint8_t clear = 0;

    // Lecture du registre de statut
    err = gt911_i2c_read(dev, GT911_REG_STATUS, &status, 1);

    // Pas de nouveau point
    if ((status & 0x80) == 0)
        return ESP_OK;

    uint8_t touch_cnt = status & 0x0F;
    if (touch_cnt == 0 || touch_cnt > GT911_MAX_POINTS)
    {
        // Clear le flag de statut
        gt911_i2c_write(dev, GT911_REG_STATUS, &clear, 1);
        return ESP_OK;
    }

    // Lire les points
    uint8_t buf[(8 * GT911_MAX_POINTS) + 1] = {0};
    err = gt911_i2c_read(dev, GT911_REG_POINTS_START, buf, touch_cnt * 8);
    if (err != ESP_OK)
        return err;

    // Effacer le flag "data ready"
    gt911_i2c_write(dev, GT911_REG_STATUS, &clear, 1);

    portENTER_CRITICAL(&dev->lock);
    dev->data.points = touch_cnt;
    s_touch_count++;

    for (uint8_t i = 0; i < touch_cnt; i++) {
        uint8_t *p = &buf[i * 8];
        dev->data.coords[i].x = ((uint16_t)p[2] << 8) | p[1];
        dev->data.coords[i].y = ((uint16_t)p[4] << 8) | p[3];
        dev->data.coords[i].strength = ((uint16_t)p[6] << 8) | p[5];
    }
    portEXIT_CRITICAL(&dev->lock);

    return ESP_OK;
}


static esp_err_t gt911_i2c_read(gt911_t *dev, uint16_t reg, uint8_t *data, size_t len)
{
    uint8_t addr_buf[2] = {
        (uint8_t)(reg >> 8),
        (uint8_t)(reg & 0xFF),
    };

    return i2c_manager_write_read(dev->dev, addr_buf, sizeof(addr_buf), data, len);
}


static esp_err_t gt911_i2c_write(gt911_t *dev, uint16_t reg, const uint8_t *data, size_t len)
{
    uint8_t buf[2 + len];
    buf[0] = (uint8_t)(reg >> 8);
    buf[1] = (uint8_t)(reg & 0xFF);
    memcpy(&buf[2], data, len);

    return i2c_manager_write(dev->dev, buf, sizeof(buf));
}


static esp_err_t gt911_read_cfg(gt911_t *dev)
{
    uint8_t buf[4];

    // Lire le Product ID (3 octets)
    ESP_RETURN_ON_ERROR(
            gt911_i2c_read(dev, 0x8140, buf, 3),
            TAG, "GT911 read product ID failed!"
            );

    // Lire la version de configuration (1 octet)
    ESP_RETURN_ON_ERROR(
            gt911_i2c_read(dev, 0x8047, buf + 3, 1),
            TAG, "GT911 read config version failed!"
            );

    ESP_LOGI(TAG, "TouchPad_ID: 0x%02x 0x%02x 0x%02x", buf[0], buf[1], buf[2]);
    ESP_LOGI(TAG, "TouchPad_Config_Version: 0x%02x", buf[3]);

    return ESP_OK;
}


static esp_err_t gt911_reset(gt911_t *gt911)
{
    if (gt911->rst_pin != GPIO_NUM_NC)
    {
        ESP_RETURN_ON_ERROR(gpio_set_level(gt911->rst_pin, 0), TAG, "GPIO set level error!");
        vTaskDelay(pdMS_TO_TICKS(10));
        ESP_RETURN_ON_ERROR(gpio_set_level(gt911->rst_pin, 1), TAG, "GPIO set level error!");
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    return ESP_OK;
}


/* ---- Touch wake-up (lot 2): the controller stays awake (Green mode, about 5 mA) and INT (GPIO48, active LOW, high at rest) wakes the
 * light sleep. Measured in lot 0 on the desk board: INT pulses 15 ms low every 15 ms while a finger is down, and a tap woke the board 24
 * times of 24 (then 30 of 30) with the read of 0x814E done 3 ms after the wake-up. ---- */

static void gt911_isr_on(gt911_t *gt911)
{
    if (gt911->int_pin == GPIO_NUM_NC)
        return;
    gpio_set_intr_type(gt911->int_pin, GPIO_INTR_POSEDGE);      /* as gt911_hw_reset() leaves it: the end of the active phase of INT */
    gpio_intr_enable(gt911->int_pin);
}


esp_err_t gt911_peek(gt911_t *dev, gt911_peek_t *out)
{
    uint8_t status = 0;
    uint8_t clear = 0;

    memset(out, 0, sizeof(*out));
    if (dev->dev == NULL)
        return ESP_ERR_INVALID_STATE;

    esp_err_t err = gt911_i2c_read(dev, GT911_REG_STATUS, &status, 1);
    if (err != ESP_OK)
        return err;
    out->read_ok = true;
    out->status = status;
    if ((status & 0x80) == 0)
        return ESP_OK;

    const uint8_t n = status & 0x0F;
    if (n > 0 && n <= GT911_MAX_POINTS)
    {
        uint8_t p[8] = {0};
        if (gt911_i2c_read(dev, GT911_REG_POINTS_START, p, sizeof(p)) == ESP_OK)
            out->size = (uint16_t)(p[5] | (p[6] << 8));
    }
    /* The flag is cleared so that INT goes back to rest: the controller repeats it every period as long as the host has not read */
    return gt911_i2c_write(dev, GT911_REG_STATUS, &clear, 1);
}


int gt911_int_level(const gt911_t *gt911)
{
    return gpio_get_level(gt911->int_pin);
}


bool gt911_is_asleep(void)
{
    return s_asleep;
}


gt911_arm_t gt911_wake_arm(gt911_t *gt911)
{
    if (gt911->dev == NULL || gt911->int_pin == GPIO_NUM_NC)
        return GT911_ARM_BUS_ERROR;
    if (s_asleep && gt911_exit_sleep(gt911) != ESP_OK)
        return GT911_ARM_BUS_ERROR;

    gt911_wake_disarm(gt911);                   /* a wake source of an earlier arming, if any */
    /* The wake-up is on the LEVEL (the sleep needs it): with the GPIO interrupt still enabled the level type would storm it (the same trap
     * as the buttons, power_manager_task.c). The touch task has no interrupt until gt911_exit_sleep() or the next reset gives it back. */
    gpio_intr_disable(gt911->int_pin);

    /* Read and clear the data-ready flag until INT is back at rest (high): a light sleep refuses to start while its wake source is
     * already due, and armed on an active INT the board would wake at once, again and again (a finger down keeps INT active). */
    const int64_t t0 = esp_timer_get_time();
    for (;;)
    {
        gt911_peek_t p;
        if (gt911_peek(gt911, &p) != ESP_OK)
            return GT911_ARM_BUS_ERROR;
        if (gpio_get_level(gt911->int_pin) == 1)
            break;
        if (esp_timer_get_time() - t0 > GT911_ARM_DRAIN_US)
            return GT911_ARM_INT_ACTIVE;
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    gpio_pullup_en(gt911->int_pin);             /* a floating INT must not wake the board; also keeps the pad as configured while asleep */
    gpio_wakeup_enable(gt911->int_pin, GPIO_INTR_LOW_LEVEL);
    s_wake_armed = true;
    return GT911_ARM_OK;
}


void gt911_wake_disarm(gt911_t *gt911)
{
    if (!s_wake_armed)
        return;
    gpio_wakeup_disable(gt911->int_pin);
    gpio_pullup_dis(gt911->int_pin);
    s_wake_armed = false;
}


uint32_t gt911_touch_count(void)
{
    return s_touch_count;
}


bool gt911_wait_rest(gt911_t *gt911, uint32_t timeout_ms)
{
    if (gt911->dev == NULL || gt911->int_pin == GPIO_NUM_NC)
        return false;
    const int64_t t0 = esp_timer_get_time();
    unsigned quiet = 0;
    for (;;)
    {
        gt911_peek_t p;
        if (gt911_peek(gt911, &p) != ESP_OK)
            return false;
        /* A finger that stays is reported at every period, so INT alone (high between two pulses) does not say it is up: the reads in a row
         * must also hold no point */
        const bool point = (p.status & 0x80) && (p.status & 0x0F) > 0;
        if (!point && gpio_get_level(gt911->int_pin) == 1)
        {
            if (++quiet >= GT911_REST_QUIET_POLLS)
                return true;
        }
        else
            quiet = 0;
        if ((esp_timer_get_time() - t0) / 1000 >= (int64_t)timeout_ms)
            return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}


void gt911_hold(gt911_t *gt911)
{
    if (s_asleep)
        return;
    gt911_wake_disarm(gt911);
    gpio_intr_disable(gt911->int_pin);          /* no touch is read: the board is awake for a cycle, not for the user */
}

#endif
