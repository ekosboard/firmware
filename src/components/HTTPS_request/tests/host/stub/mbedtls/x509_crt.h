/* Model of the part of mbedtls (ESP-IDF 6.0.1, components/mbedtls/mbedtls/include/mbedtls/x509_crt.h, asn1.h) that
 * crt_candidate.c touches: the same fields in the same roles, not the real header (the host has no mbedtls). The
 * layout on the board is checked by the build, the behaviour of mbedtls_x509_crt_free() by test_crt_candidate.c, which
 * copies its logic from x509_crt.c. */
#ifndef STUB_X509_CRT_H
#define STUB_X509_CRT_H

#include <stddef.h>

#define MBEDTLS_PRIVATE(x) x

typedef struct mbedtls_asn1_buf {
    int tag;
    size_t len;
    unsigned char *p;
} mbedtls_asn1_buf;

typedef struct mbedtls_asn1_named_data {
    mbedtls_asn1_buf oid;
    mbedtls_asn1_buf val;
    struct mbedtls_asn1_named_data *next;
    unsigned char next_merged;
} mbedtls_asn1_named_data;

typedef struct mbedtls_x509_crt {
    int own_buffer;
    mbedtls_asn1_buf raw;
    mbedtls_asn1_buf subject_raw;
    mbedtls_asn1_named_data subject;
    struct mbedtls_x509_crt *next;
} mbedtls_x509_crt;

typedef mbedtls_asn1_named_data mbedtls_x509_name;

#endif
