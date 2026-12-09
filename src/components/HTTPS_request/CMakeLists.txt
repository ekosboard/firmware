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

# The version gate of crt_bundle_ekos.c is a #warning: the IDF builds with -Werror, which would make it an error.
set_source_files_properties("crt_bundle_ekos.c" PROPERTIES COMPILE_OPTIONS "-Wno-error=cpp")
