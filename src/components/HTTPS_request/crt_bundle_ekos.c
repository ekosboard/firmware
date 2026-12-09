#include "crt_bundle_ekos.h"
#include "crt_candidate.h"

#include "esp_crt_bundle.h"
#include "sdkconfig.h"

#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY)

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
