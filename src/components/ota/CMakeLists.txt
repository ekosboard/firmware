idf_component_register(
    SRCS 
    "ota_context.c"
    "ota_session.c"
    "ota_validation.c"

    INCLUDE_DIRS
    "include"

    REQUIRES
    app_update
    esp_timer
)
