#include "EPD.h"
#include "UI.h"
#include "display/lv_display.h"
#include <time.h>

/* An empty layout (no widget on this screen) shows the "ready" system screen instead of a blank panel (design
 * spec 3.5, ekos-firmware#20): it is the screen LVGL loads for it. A widget placed later is drawn into the
 * LVGL screen of its own screen, which is then loaded by lvgl_show_screen() (widget_manager_task.c). */
static bool screen_is_empty(const screen_t *screen)
{
    return screen->widget_display_list == NULL;
}

/* Puts "ready" on the display unless it already is there (a screen is called once: the e-paper keeps it). */
static void show_ready(void)
{
    if (ui_system_screen_shown() != UI_SYS_READY)
        draw_screen_ready();
}

/* Clears all elements from the specified LVGL screen object. */
/* @Parameters: */
/*     - Pointer to the LVGL screen object to be cleared. */
/*     - An optional pointer to a function that clears the display buffer. */
void lvgl_clear_screen(screen_t *screen, void (*clear)(void))
{
    widget_node_t *head = screen->widget_display_list;

    if (lvgl_lock(-1))
    {
        while (head != NULL)
        {
            if (head->widget->lv_obj != NULL)
            {
                head->widget->erase_function();
            }
            head = head->next;
        }
        lv_obj_clean(screen->lv_screen);
        if (clear != NULL)
        {
            clear();
        }
        lvgl_unlock();
    }
}

/* Draws all widgets in the widget_display_list on the specified screen. */
/* @Parameters: */
/*     - Pointer to the LVGL screen object to be drawed. */
/*     - An optional pointer to a function that clears the display buffer. */
void lvgl_draw_screen(screen_t *screen, void (*clear)(void))
{
    if (screen_is_empty(screen))
    {
        show_ready();
        return;
    }

    widget_node_t *head = screen->widget_display_list;

    if (lvgl_lock(-1))
    {
        if (clear != NULL)
        {
            clear();
        }

        while (head != NULL)
        {
            if (head->widget->lv_obj == NULL)
            {
                head->widget->draw_function(screen->lv_screen);
            }
            head = head->next;
        }

        /* if (clear != NULL) */
        /* { */
        /*     clear(); */
        /* } */
        lv_screen_load(screen->lv_screen);
        lvgl_unlock();
    }
}

void lvgl_force_refresh_screen(screen_t *screen, void (*clear)(void))
{
    epd_reset_refresh_counter();

    if (lvgl_lock(-1))
    {
        if (clear != NULL)
        {
            clear();
        }

        if (screen != NULL)
        {
            lv_obj_invalidate(screen->lv_screen);
            /* A system screen on the display ("ready", the setup screens) is the one that must be refreshed */
            lv_obj_t *active = lv_screen_active();
            if (active != screen->lv_screen)
                lv_obj_invalidate(active);
            lv_refr_now(NULL);
            /* The redraw is flushed (synchronously, under the lock): the full refresh is over, count 0 */
            epd_refresh_full_done();
        }

        lvgl_unlock();
    }
}

/* True when this screen is what the display shows: its own LVGL screen, or "ready" for an empty layout (the system
 * screens, pairing, offline, config and the others, are loaded as screens of their own, which is what the display
 * shows until a widget screen replaces them). */
bool lvgl_screen_is_loaded(screen_t *screen)
{
    bool loaded = false;

    if (screen != NULL && lvgl_lock(-1))
    {
        if (screen_is_empty(screen))
            loaded = (ui_system_screen_shown() == UI_SYS_READY);
        else
            loaded = (lv_screen_active() == screen->lv_screen);
        lvgl_unlock();
    }
    return loaded;
}

/* Draws the widgets of the screen that are not drawn yet into its LVGL screen, without loading it. A widget that
 * is registered but not drawn cannot be updated or erased (its LVGL object is NULL), so a screen that sits behind
 * a system screen while the app edits it must be prepared first. LVGL sends only the loaded screen to the
 * e-paper, so this costs no refresh. */
void lvgl_prepare_screen(screen_t *screen)
{
    if (screen == NULL || screen_is_empty(screen))
        return;

    if (lvgl_lock(-1))
    {
        for (widget_node_t *head = screen->widget_display_list; head != NULL; head = head->next)
        {
            if (head->widget->lv_obj == NULL)
                head->widget->draw_function(screen->lv_screen);
        }
        lvgl_unlock();
    }
}

/* Puts the screen on the display and refreshes it in full: what lvgl_force_refresh_screen() does, after loading
 * the screen when another one is up. A widget registered on a screen that is not loaded is drawn into its LVGL
 * screen only, so nothing reaches the e-paper until the screen is loaded (fw#70: the setup screen stayed on the
 * display after the wizard, until the board went back to IDLE). */
void lvgl_show_screen(screen_t *screen, void (*clear)(void))
{
    if (screen == NULL)
        return;

    if (screen_is_empty(screen))
    {
        show_ready();
        lvgl_force_refresh_screen(screen, clear);
        return;
    }

    if (lvgl_lock(-1))
    {
        if (lv_screen_active() != screen->lv_screen)
        {
            for (widget_node_t *head = screen->widget_display_list; head != NULL; head = head->next)
            {
                if (head->widget->lv_obj == NULL)
                    head->widget->draw_function(screen->lv_screen);
            }
            lv_screen_load(screen->lv_screen);
        }
        lvgl_unlock();
    }

    lvgl_force_refresh_screen(screen, clear);
}

/* Switches the active screen in LVGL to the specified screen and optionally clears the display buffer. */
/* @Parameters: */
/*     - A pointer to the screen_t structure representing the screen to switch to. */
/*     - An optional pointer to a function that clears the display buffer. */
void lvgl_switch_screen(screen_t *screen, void (*clear)(void))
{
    if (screen_is_empty(screen))
    {
        show_ready();
        return;
    }

    if (lvgl_lock(-1))
    {
        if (clear != NULL)
        {
            clear();
        }
        lv_screen_load(screen->lv_screen);
        lvgl_unlock();
    }
}
