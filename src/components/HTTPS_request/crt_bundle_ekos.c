#include "crt_bundle_ekos.h"
#include "crt_candidate.h"

#include "esp_crt_bundle.h"
#include "esp_idf_version.h"
#include "sdkconfig.h"

#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY)

/* IDF WORKAROUND, TO REMOVE WHEN ESP-IDF FIXES IT (fw#85).
 * The bug: esp_crt_ca_cb_callback() (mbedtls/esp_crt_bundle/esp_crt_bundle.c) calloc's the subject name and the oid and
 * val buffers of each CA candidate one by one, and mbedtls_x509_crt_free() does not free them: about 250 bytes of internal
 * RAM lost per TLS handshake. Measured on ESP-IDF 6.0.1 (the only version this wrapper is validated on); no upstream issue
 * or fix was found on 2026-12-09.
 * How to tell it is fixed (the host test cannot, it models the structures): flash an image WITHOUT this wrapper (use
 * esp_crt_bundle_attach in HTTPS_request*.c) on the new IDF and read the free internal RAM with the Wi-Fi off, at several
 * consecutive wakes that each do a TLS request (log it, or the "before the request" line of a calendar widget): it must
 * stay constant to a few bytes (on 6.0.1 it falls by about 250 per wake). Or run the heap trace of fw#85 over two Wi-Fi
 * cycles (CLAUDE.md, "Internal RAM lost at every TLS handshake") and check that no block from esp_crt_copy_asn1 stays.
 * If it is fixed: delete crt_bundle_ekos.c, crt_candidate.c, tests/host and put esp_crt_bundle_attach back. */
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(6, 0, 1)
#warning "re-check fw#85: is esp_crt_ca_cb_callback() still leaking? if not, remove ekos_crt_bundle_attach()"
#endif

/* The callback ESP-IDF installs (esp_crt_ca_cb_callback in esp_crt_bundle.c, static), read back from the configuration
 * after esp_crt_bundle_attach(). */
static mbedtls_x509_crt_ca_cb_t s_idf_ca_cb;

static int ekos_ca_cb(void *ctx, const mbedtls_x509_crt *child, mbedtls_x509_crt **candidate_cas)
{
    const int ret = s_idf_ca_cb(ctx, child, candidate_cas);
    if (ret == 0)
    {
        for (mbedtls_x509_crt *c = *candidate_cas; c != NULL; c = c->next)
            ekos_crt_own_in_one_block(c);
    }
    return ret;
}

#endif /* CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY */

esp_err_t ekos_crt_bundle_attach(void *conf)
{
    const esp_err_t ret = esp_crt_bundle_attach(conf);
#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY)
    if (ret == ESP_OK && conf != NULL)
    {
        mbedtls_ssl_config *ssl_conf = (mbedtls_ssl_config *)conf;
        if (ssl_conf->MBEDTLS_PRIVATE(f_ca_cb) != NULL && ssl_conf->MBEDTLS_PRIVATE(f_ca_cb) != ekos_ca_cb)
        {
            s_idf_ca_cb = ssl_conf->MBEDTLS_PRIVATE(f_ca_cb);
            mbedtls_ssl_conf_ca_cb(ssl_conf, ekos_ca_cb, ssl_conf->MBEDTLS_PRIVATE(p_ca_cb));
        }
    }
#endif
    return ret;
}
