set(GEN_SCRIPT   ${CMAKE_CURRENT_LIST_DIR}/scripts/gen_widgets.py)
set(GEN_HEADER   ${CMAKE_CURRENT_LIST_DIR}/include/widget_autogen.h)
set(GEN_SOURCE   ${CMAKE_CURRENT_LIST_DIR}/widget_autogen.c)
set(KCONFIG_FILE ${CMAKE_CURRENT_LIST_DIR}/Kconfig.projbuild)
set(SDKCONFIG    ${CMAKE_CURRENT_LIST_DIR}/../../sdkconfig)

# ── Phase CONFIGURE : génère Kconfig.projbuild depuis les .c détectés
execute_process(
    COMMAND python3 ${GEN_SCRIPT} --kconfig-only
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    RESULT_VARIABLE GEN_KCONFIG_RESULT
    ERROR_VARIABLE  GEN_KCONFIG_ERROR
)
if(NOT GEN_KCONFIG_RESULT EQUAL 0)
    message(FATAL_ERROR "gen_widgets.py --kconfig-only failed:\n${GEN_KCONFIG_ERROR}")
endif()

# ── Lecture de sdkconfig pour filtrer les sources widget
file(GLOB ALL_WIDGET_SOURCES "${CMAKE_CURRENT_LIST_DIR}/widget/*.c")
file(GLOB WIDGET_HEADERS     "${CMAKE_CURRENT_LIST_DIR}/include/widget/*.h")

set(WIDGET_SOURCES "")
set(TEMPLATE_DIR ${CMAKE_CURRENT_LIST_DIR}/../../littlefs/template)

if(EXISTS ${SDKCONFIG})
    file(STRINGS ${SDKCONFIG} SDKCONFIG_LINES)
    foreach(SRC ${ALL_WIDGET_SOURCES})
        get_filename_component(WIDGET_NAME ${SRC} NAME_WE)   # ex: stock_chart
        string(TOUPPER ${WIDGET_NAME} WIDGET_NAME_UPPER)     # ex: STOCK_CHART
        set(CONFIG_KEY "CONFIG_WIDGET_${WIDGET_NAME_UPPER}=y")
        if(${CONFIG_KEY} IN_LIST SDKCONFIG_LINES)
            list(APPEND WIDGET_SOURCES ${SRC})
        endif()
    endforeach()
else()
    # sdkconfig absent (premier configure après fullclean) :
    # on inclut tout, le premier build après menuconfig corrigera
    message(WARNING "sdkconfig not found — including all widget sources as fallback")
    set(WIDGET_SOURCES ${ALL_WIDGET_SOURCES})
endif()

# Les gabarits des widgets compilés sont embarqués dans l'image applicative (un gabarit par widget,
# mêmes widgets que les sources) : widget_templates_sync() les écrit dans LittleFS au démarrage.
set(WIDGET_TEMPLATES "")
foreach(SRC ${WIDGET_SOURCES})
    get_filename_component(WIDGET_NAME ${SRC} NAME_WE)
    list(APPEND WIDGET_TEMPLATES ${TEMPLATE_DIR}/${WIDGET_NAME}.json)
endforeach()

message(STATUS "EKOS widgets enabled: ${WIDGET_SOURCES}")

idf_component_register(
    SRCS
    ${WIDGET_SOURCES}
    "widget_autogen.c"
    "widget_schedule.c"
    "widget_utils/widget_align.c"
    "widget_utils/widget_drawn.c"
    "widget_utils/widget_frame.c"
    "widget_utils/clock_model.c"
    "widget_utils/climate_model.c"
    "widget_utils/side_bar_model.c"
    "widget_utils/side_bar_status.c"
    "widget_utils/battery_display_model.c"
    "widget_utils/simple_date_model.c"
    "widget_utils/stock_chart_model.c"
    "widget_utils/stock_chart_source.c"
    "widget_utils/air_quality.c"
    "widget_utils/widget_json.c"
    "widget_utils/widget_list.c"
    "widget_utils/widget_list_json.c"
    "widget_utils/widget_template_loader.c"
    "widget_utils/widget_config_list.c"
    "widget_utils/widget_template_interval.c"
    "widget_utils/widget_template_sync.c"
    "widget_utils/weather_data.c"
    "widget_utils/weather_view.c"
    "widget_utils/weather_widget.c"
    "widget_utils/http_button_logic.c"
    "widget_utils/calendar_view.c"
    "widget_utils/calendar_week_layout.c"
    "widget_utils/calendar_week.c"
    "widget_utils/calendar_feed.c"
    "widget_utils/calendar_events.c"
    "widget_utils/json_path.c"
    "widget_utils/json_value_logic.c"

    INCLUDE_DIRS
    "include"

    EMBED_TXTFILES
    ${WIDGET_TEMPLATES}

    REQUIRES
    UI
    lvgl
    filesystem_interface
    screen_manager
    data_providers
    caldav
    ical
    nvs_flash
    HTTPS_request
)

add_custom_command(
    OUTPUT  ${GEN_SOURCE} ${GEN_HEADER}
    COMMAND python3 ${GEN_SCRIPT} --codegen-only
    DEPENDS ${ALL_WIDGET_SOURCES} ${WIDGET_HEADERS} ${GEN_SCRIPT}
    ${CMAKE_CURRENT_LIST_DIR}/../../littlefs/template
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    COMMENT "Generating widget_autogen.h/.c"
)

add_custom_target(gen-widgets ALL DEPENDS ${GEN_SOURCE} ${GEN_HEADER})
add_dependencies(${COMPONENT_LIB} gen-widgets)
