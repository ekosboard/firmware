#ifndef CRT_CANDIDATE_H
#define CRT_CANDIDATE_H

#include "mbedtls/x509_crt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Re-owns the buffers of a CA candidate as esp_crt_ca_cb_callback() (ESP-IDF 6.0.1, esp_crt_bundle.c) builds it, so that
 * mbedtls_x509_crt_free() releases them (fw#85). The candidate has raw.p NULL, a subject_raw.p, and an oid.p and a val.p
 * on each named data of subject, every one a block of its own (calloc); mbedtls_x509_crt_free() frees the named data
 * of subject.next (shallow) and raw.p when own_buffer is set, and nothing else: those buffers were lost at every
 * TLS handshake.
 * The buffers are copied into one block that becomes raw.p with own_buffer, and the separate blocks are freed. A
 * certificate that has a raw.p (a parsed one) is left alone. If the one block cannot be allocated nothing changes
 * (the candidate works, and leaks as it did). */
void ekos_crt_own_in_one_block(mbedtls_x509_crt *crt);

#ifdef __cplusplus
}
#endif

#endif
