# The request and the answer of a CalDAV server (calendar-query REPORT, multistatus). Pure C, no ESP-IDF call: it is also
# built on the host (tests/host/run.sh). The network is the job of the widget (HTTPS_request).
idf_component_register(
    SRCS
    "caldav_multistatus.c"
    "caldav_request.c"

    INCLUDE_DIRS
    "include"
)
