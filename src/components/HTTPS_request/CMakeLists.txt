idf_component_register(
    SRCS
    "HTTPS_request.c"
    "HTTPS_request_raw.c"
    "HTTPS_request_status.c"
    "https_url.c"
    "crt_bundle_ekos.c"
    "crt_candidate.c"

    INCLUDE_DIRS
    "include"

    REQUIRES
    filesystem_interface
    esp_http_client
    esp-tls
    mbedtls
)
