# Version of the API the firmware announces (device-info, api_version): the `info.version` of the spec.
include(${CMAKE_CURRENT_LIST_DIR}/api_version.cmake)
set(EKOS_API_SPEC ${CMAKE_CURRENT_LIST_DIR}/../../../api/openapi.yaml)
ekos_read_api_version(${EKOS_API_SPEC} EKOS_API_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${EKOS_API_SPEC})

idf_component_register(
    SRCS
    "HTTP_server.c"
    "api/system/config_dispatcher.c"
    "api/system/config/cfg_auth_mode.c"
    "api/system/config/cfg_auth_token.c"
    "api/system/config/cfg_complete.c"
    "api/system/config/cfg_device_info.c"
    "api/system/config/cfg_ping.c"
    "api/system/config/cfg_diagnostic.c"
    "api/system/config/cfg_reboot.c"
    "api/system/config/cfg_timezone.c"
    "api/system/config/cfg_session.c"
    "api/system/config/cfg_session_body.c"
    "api/system/config/cfg_time_format.c"
    "api/system/config/cfg_time_format_body.c"
    "api/system/config/cfg_time.c"
    "api/system/config/cfg_time_body.c"
    "api/system/config/cfg_touch_wake.c"
    "api/system/config/cfg_touch_wake_body.c"
    "api/system/config/cfg_timeout.c"
    "api/system/ota_dispatcher.c"
    "api/system/ota/ota_abort.c"
    "api/system/ota/ota_commit.c"
    "api/system/ota/ota_info.c"
    "api/system/ota/ota_reboot.c"
    "api/system/ota/ota_start.c"
    "api/system/ota/ota_status.c"
    "api/system/ota/ota_upload.c"
    "api/system/wifi_dispatcher.c"
    "api/system/wifi/wifi_credentials.c"
    "api/system/wifi/wifi_connect.c"
    "api/system/wifi/wifi_scan.c"
    "api/system/wifi/wifi_status.c"
    "api/system/wifi/wifi_switch.c"
    "api/ui/screen_dispatcher.c"
    "api/ui/screens.c"
    "api/ui/screens/scr_active.c"
    "api/ui/screens/scr_layout.c"
    "api/ui/screens/scr_refresh.c"
    "api/ui/screens/scr_schedule.c"
    "api/ui/widgets_dispatcher.c"
    "api/ui/widgets.c"
    "api/ui/widgets/available.c"
    "api/ui/widgets/{name}.c"
    "queue/widget_update.c"
    "utils/json.c"
    "utils/json_limits.c"
    "utils/http_body.c"
    "utils/http_query.c"
    "utils/http_route.c"
    "utils/http_validate.c"
    "utils/read_http_request_content.c"
    "utils/config_timeout_ctx.c"
    "utils/http_auth.c"
    "utils/http_auth_policy.c"
    "utils/widget_name.c"

    INCLUDE_DIRS 
    "include"

    REQUIRES
    wifi
    filesystem_interface
    esp-tls 
    esp_http_server 
    esp_wifi
    UI
    ota
    data_providers
    screen_scheduler
    clock_source
    touch_wake
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE EKOS_API_VERSION="${EKOS_API_VERSION}")
