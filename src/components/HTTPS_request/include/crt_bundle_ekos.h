#ifndef CRT_BUNDLE_EKOS_H
#define CRT_BUNDLE_EKOS_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Drop-in for esp_crt_bundle_attach() in esp_http_client_config_t.crt_bundle_attach.
 *
 * With CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY (needed for calendar.google.com) ESP-IDF 6.0.1 verifies
 * through a callback (esp_crt_ca_cb_callback) that builds a CA candidate for each certificate it finds in the bundle:
 * the candidate is freed by mbedtls_x509_crt_free(), which does not free the name of the subject (subject_raw.p) nor
 * the oid and val buffers of its named data (they are calloc'd one by one). Every TLS handshake therefore loses about
 * 250 bytes of internal RAM for good (fw#85: 9 blocks of 2 to 99 bytes per handshake, seen with the heap trace). This
 * wrapper installs a callback that calls the one of the IDF and then puts those buffers in one block that the
 * candidate owns (raw.p with own_buffer), so mbedtls frees it with the candidate.
 * Without the option it is esp_crt_bundle_attach() as is. */
esp_err_t ekos_crt_bundle_attach(void *conf);

#ifdef __cplusplus
}
#endif

#endif
