#ifndef STUB_ESP_HEAP_CAPS_H
#define STUB_ESP_HEAP_CAPS_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#define MALLOC_CAP_INTERNAL 1u
#define MALLOC_CAP_SPIRAM 2u
#define MALLOC_CAP_8BIT 4u
extern size_t stub_free_internal;       /* what a test says the internal RAM has left */
static inline size_t heap_caps_get_free_size(uint32_t caps) { return caps == MALLOC_CAP_INTERNAL ? stub_free_internal : 8000000u; }
static inline size_t heap_caps_get_minimum_free_size(uint32_t caps) { (void)caps; return 20000u; }
static inline size_t heap_caps_get_largest_free_block(uint32_t caps) { (void)caps; return 30000u; }
static inline void *heap_caps_malloc(size_t n, uint32_t caps) { (void)caps; return malloc(n); }
#endif
