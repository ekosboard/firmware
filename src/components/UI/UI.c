#include "UI.h"
#include "EPD.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "widget.h"
#include <stdint.h>
#include <stdio.h>

static display_t display;

static volatile bool s_display_ready = true;
static volatile bool s_modal = false;
static lv_obj_t *s_modal_prev = NULL;


/* Initializes the display structure with screens and widget containers */
/* @Parameters: None */
/* @Return: None */
/* @Details: Sets up the `display` structure by initializing each screen’s `lv_screen`,
   setting up empty widget display lists, and assigning empty containers for each layout type. */
static void init_display_structure(void)
{
    display.widget_info_list = get_widget_list(NULL);
    int8_t screen_id = nvs_setup_state_read_screen_id();
    if (screen_id != -1)
        display.active_screen = screen_id;

    for (uint8_t i = 0; i < MAX_SCREEN; i++)
    {
        if (lvgl_lock(-1))
        {
            display.screen[i].lv_screen = lv_obj_create(NULL);
            lvgl_unlock();
        }
        display.screen[i].id = i;
        display.screen[i].widget_display_list = NULL;

        char json_path_file[WIDGET_INDEX_PATH_LEN];
        snprintf(json_path_file, sizeof(json_path_file), "%s%d%s", WIDGET_INDEX_PATH_BASE, display.screen[i].id, WIDGET_INDEX_PATH_EXT);
        init_widget_display_list_from_file(&display.screen[i].widget_display_list, json_path_file);

        for (uint8_t j = 0; j < LAYOUT_TYPE; j++)
        {
            display.screen[i].containers[j].widget = NULL;
        }
    }
}

/* Retrieves the main display structure */
/* @Parameters: None */
/* @Return:
   - display_t*: Pointer to the main `display_t` structure used throughout the UI module. */
/* @Details: Provides access to the initialized display structure, allowing other components
   to reference the main display and access its screens, active screen index, and widgets. */
display_t *get_main_display(void)
{
    return &display;
}

/* Retrieves the currently active screen structure */
/* @Parameters: None */
/* @Return:
   - Pointer to the currently active `screen_t` structure based on the active screen index. */
/* @Details: Provides access to the screen structure that is currently active on the main display.
   This function allows other components to interact with the active screen, such as drawing widgets,
   updating UI elements, and handling screen-specific settings. */
screen_t *get_active_screen(void)
{
    display_t *display = get_main_display();
    return &display->screen[display->active_screen];
}

esp_err_t set_active_screen(uint8_t screen_id)
{
    display_t *display = get_main_display();
    if (screen_id == display->active_screen)
        return ESP_OK;

    if (screen_id >= MAX_SCREEN)
        return ESP_FAIL;

    if (nvs_setup_state_write_screen_id(screen_id) != ESP_OK)
        return ESP_FAIL;

    display->active_screen = screen_id;
    return ESP_OK;
}

/* Initializes the user interface by setting up the display and widget lists */
/* @Parameters: None */
/* @Return:
   - ESP_OK: User interface initialized successfully.
   - ESP_FAIL: User interface initialization failed. */
/* @Details: Invokes LVGL initialization for the main display structure, initializes the
   widget list, and configures the display structure with screens and containers. */
esp_err_t init_ui(void)
{
    /* Once: a start on an empty cell (battery_policy.c) brings the UI up early to draw its screen, and the
     * normal start then asks again */
    static bool s_ui_initialised = false;
    if (s_ui_initialised)
        return ESP_OK;

    esp_err_t err = init_lvgl(&display);
    if (err != ESP_OK)
        return ESP_FAIL;

    init_widget_list();
    init_display_structure();

    s_ui_initialised = true;
    return ESP_OK;
}


void ui_display_set_ready(bool ready)
{
    s_display_ready = ready;
}

bool ui_display_ready(void)
{
    return s_display_ready;
}

bool ui_modal_active(void)
{
    return s_modal;
}

/* Takes the display for a modal screen. Idempotent: a second call (the factory screen replacing the network
 * one while the user keeps holding) keeps the screen that was there first. */
void ui_modal_begin(void)
{
    if (s_modal)
        return;

    if (lvgl_lock(-1))
    {
        s_modal_prev = lv_screen_active();
        s_modal = true;
        lvgl_unlock();
    }
}

/* Waits (bounded) until no modal screen is up. Not to be called with the LVGL lock held. */
void ui_modal_wait_end(uint32_t timeout_ms)
{
    for (uint32_t waited = 0; s_modal && waited < timeout_ms; waited += 100)
        vTaskDelay(pdMS_TO_TICKS(100));
}

bool ui_modal_end(void)
{
    if (!s_modal)
        return false;

    lv_obj_t *prev = s_modal_prev;
    s_modal_prev = NULL;
    s_modal = false;        /* the screen manager takes requests again */

    bool reloaded = false;
    if (lvgl_lock(-1))
    {
        bool widget_screen = false;
        for (uint8_t i = 0; i < MAX_SCREEN; i++)
        {
            if (display.screen[i].lv_screen == prev)
                widget_screen = true;
        }

        /* A system screen (pairing, "Wi-Fi failed") is loaded again if it is still there: a new one deletes the
         * old one, and a deleted object must not be loaded. */
        if (prev != NULL && !widget_screen && lv_obj_is_valid(prev))
        {
            xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
            lv_screen_load(prev);
            reloaded = true;
        }
        lvgl_unlock();
    }
    return reloaded;
}
