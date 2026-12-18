#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#define MALLOC_CAP_INTERNAL 1u
#define MALLOC_CAP_SPIRAM 2u
#define MALLOC_CAP_8BIT 4u
extern size_t harness_free_internal;
extern size_t harness_free_psram;
static inline size_t heap_caps_get_free_size(uint32_t caps) { return caps == MALLOC_CAP_INTERNAL ? harness_free_internal : harness_free_psram; }
static inline size_t heap_caps_get_minimum_free_size(uint32_t caps) { (void)caps; return 20000u; }
static inline size_t heap_caps_get_largest_free_block(uint32_t caps) { (void)caps; return 30000u; }
static inline void *heap_caps_malloc(size_t sz, uint32_t caps) { (void)caps; return malloc(sz); }
