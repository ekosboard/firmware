#ifndef SHIM_SNTP_CLOCK_SOURCE_H
#define SHIM_SNTP_CLOCK_SOURCE_H
#include <sys/time.h>
void clock_source_note_sntp(struct timeval *tv);
#endif
