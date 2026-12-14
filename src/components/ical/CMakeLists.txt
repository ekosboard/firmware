# Reader of iCalendar feeds. Pure C, no ESP-IDF call: it is also built on the host (tests/host/run.sh).
idf_component_register(
    SRCS
    "ical.c"
    "ical_rrule.c"
    "ical_zone.c"

    INCLUDE_DIRS
    "include"
)
