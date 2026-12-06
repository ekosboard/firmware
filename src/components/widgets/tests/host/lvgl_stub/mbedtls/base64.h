#ifndef STUB_BASE64_H
#define STUB_BASE64_H
#include <stddef.h>
static inline int mbedtls_base64_encode(unsigned char *d, size_t dl, size_t *ol, const unsigned char *s, size_t sl)
{ (void)d; (void)dl; (void)s; *ol = sl; return 0; }
#endif
