# Where the time of the board comes from, and what the app may change (fw#68). The rule is pure C (clock_source_core.c,
# tested on the host: tests/host/run.sh); clock_source.c is the clock, the lock and the RTC memory around it.
idf_component_register(
    SRCS
    "clock_source_core.c"
    "clock_source.c"

    INCLUDE_DIRS
    "include"
)
