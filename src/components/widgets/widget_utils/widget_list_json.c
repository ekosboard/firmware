#include "UI.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"

#include <stdio.h>
#include <stdlib.h>
#include "cJSON.h"
#include "widget.h"


/* Initializes a JSON file with an empty array for widgets */
/* @Parameters: */
/*     - json_path: Full LittleFS path of the JSON file to be created. */
/* @Return: */
/*     - ESP_OK: JSON file successfully created with an empty array. */
/*     - ESP_FAIL: Failed to create JSON object or write to file. */
static esp_err_t create_widget_display_list_json(const char *json_path)
{
    cJSON *widget_array = cJSON_CreateArray();
    if (widget_array == NULL)
    {
        return ESP_FAIL;
    }

    char *widget_array_str = cJSON_Print(widget_array);
    if (widget_array_str == NULL)
    {
        cJSON_Delete(widget_array);
        return ESP_FAIL;
    }

    esp_err_t err = write_file_lfs(json_path, widget_array_str);
    free(widget_array_str);
    cJSON_Delete(widget_array);
    return err;
}

/* Reads a JSON file containing a list of widgets and populates the widget linked list */
/* @Parameters: */
/*     - head: Pointer to the head of the linked list where widget nodes will be added. */
/*     - widget_list_json: JSON array of widgets to populate the list from. */
/* @Return: */
/*     - None */
static void populate_widget_list_from_json(widget_node_t **head, cJSON *widget_list_json)
{
    /* The file is written from the head of the list, so the nodes are appended in file order:
     * pushing each one on the head would reverse the list at every restart. */
    widget_node_t **tail = head;
    while (*tail != NULL)
        tail = &(*tail)->next;

    cJSON *json_widget = NULL;
    cJSON_ArrayForEach(json_widget, widget_list_json)
    {
        if (cJSON_IsObject(json_widget)) 
        {
            // The list stores the NAME of the widget (widget_type), never the number of the
            // firmware's enumeration, which depends on what is built (fw#24).
            cJSON *name = cJSON_GetObjectItem(json_widget, "widget_type");
            if (cJSON_IsString(name))
            {
                widget_t *new_widget = NULL;
                if (get_widget_by_name(name->valuestring, &new_widget) != ESP_OK)
                {
                    ESP_LOGW("widget_list", "screen list: '%s' is not a widget of this firmware, skipped", name->valuestring);
                    continue;
                }

                // Créer un nouveau node, ajouté en fin de liste
                widget_node_t *new_node = create_widget_display_list_node(NULL, new_widget);
                if (new_node == NULL)
                {
                    return ;
                }
                *tail = new_node;
                tail = &new_node->next;
            }
            else
            {
                ESP_LOGW("widget_list", "screen list: entry without a 'widget_type' name (old format?), skipped");
            }
        }
    }
}

/* Initializes the widget display list by checking if a JSON file exists */
/* If the file exists, it reads and populates the linked list; otherwise, creates a new JSON file */
/* @Parameters: */
/*     - head: Pointer to the head of the widget linked list to be populated. */
/*     - json_path: Name of the JSON file, relative to LFS_BASE_PATH (stored on LittleFS). */
/* @Return: */
/*     - None */
void init_widget_display_list_from_file(widget_node_t **head, const char *json_path)
{
    char full_path[MAX_PATH_LEN];
    snprintf(full_path, sizeof(full_path), "%s/%s", LFS_BASE_PATH, json_path);

    if (check_file_lfs(full_path) == ESP_OK) 
    {
        cJSON *widget_list_json = read_json_file(full_path);
        if (cJSON_IsArray(widget_list_json))
        {
            populate_widget_list_from_json(head, widget_list_json);
        }
        cJSON_Delete(widget_list_json);
    } 
    else 
    {
        create_widget_display_list_json(full_path);
    }
}

/* Creates a JSON array from the current widget linked list and writes it to a JSON file */
/* @Parameters: */
/*     - head: Pointer to the head of the widget linked list to serialize to JSON. */
/* @Return: */
/*     - ESP_OK: JSON array successfully created and written to file. */
/*     - ESP_FAIL: Failed to create JSON array or write to file. */
esp_err_t update_widget_display_list_json(widget_node_t *head, uint8_t screen_id)
{
    cJSON *json_array = cJSON_CreateArray();
    if (json_array == NULL)
    {
        return ESP_FAIL;
    }

    widget_node_t *current = head;
    while (current != NULL)
    {
        cJSON *json_widget = cJSON_CreateObject();
        cJSON_AddStringToObject(json_widget, "widget_type", get_widget_type_to_string(current->widget->type));
        cJSON_AddItemToArray(json_array, json_widget);
        current = current->next;
    }

    char *widget_list_str = cJSON_Print(json_array);
    if (widget_list_str == NULL)
    {
        cJSON_Delete(json_array);
        return ESP_FAIL;
    }

    char json_path_file[MAX_PATH_LEN];
    snprintf(json_path_file, sizeof(json_path_file), "%s/%s%d%s", LFS_BASE_PATH, WIDGET_INDEX_PATH_BASE, screen_id, WIDGET_INDEX_PATH_EXT);

    esp_err_t err = write_file_lfs(json_path_file, widget_list_str);

    free(widget_list_str);
    cJSON_Delete(json_array);
    return err;
}
