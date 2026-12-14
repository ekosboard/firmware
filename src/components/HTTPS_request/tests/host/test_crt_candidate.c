/* Host test of crt_candidate.c (fw#85): a CA candidate built the way esp_crt_ca_cb_callback() of ESP-IDF 6.0.1 builds it,
 * freed the way mbedtls_x509_crt_free() + mbedtls_free() free it, under LeakSanitizer. */
#include <sanitizer/lsan_interface.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crt_candidate.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* mbedtls_x509_crt_free() of x509_crt.c (3198-3225), the parts that matter here: the shallow free of subject.next and
 * issuer.next (mbedtls_asn1_free_named_data_list_shallow: the nodes, not their buffers), raw.p if own_buffer; then the
 * caller's mbedtls_free() of the structure (x509_crt.c 3086-3088). */
static void model_x509_crt_free(mbedtls_x509_crt *crt)
{
    for (mbedtls_asn1_named_data *n = crt->subject.next, *nx; n != NULL; n = nx) {
        nx = n->next;
        free(n);
    }
    if (crt->raw.p != NULL && crt->MBEDTLS_PRIVATE(own_buffer))
        free(crt->raw.p);
    free(crt);
}

/* esp_crt_ca_cb_callback() + esp_crt_copy_asn1() of esp_crt_bundle.c (453-535), on an issuer of n_rdn names whose
 * oid is 3 bytes and whose value is 1 + 7 * i bytes, a subject_raw of name_len bytes. */
static mbedtls_x509_crt *build_like_idf(int n_rdn, size_t name_len, int zero_len_value)
{
    mbedtls_x509_crt *c = calloc(1, sizeof(*c));
    c->subject_raw.len = name_len;
    c->subject_raw.p = calloc(1, name_len);
    memset(c->subject_raw.p, 0x5a, name_len);
    mbedtls_asn1_named_data *dst = &c->subject;
    for (int i = 0; i < n_rdn; i++) {
        dst->oid.len = 3;
        dst->oid.p = calloc(1, 3);
        memset(dst->oid.p, 0x10 + i, 3);
        dst->val.len = zero_len_value && i == 1 ? 0 : (size_t)(1 + 7 * i);
        dst->val.p = calloc(1, dst->val.len);
        memset(dst->val.p, 0x20 + i, dst->val.len);
        if (i + 1 < n_rdn) {
            dst->next = calloc(1, sizeof(*dst));
            dst = dst->next;
        }
    }
    return c;
}

static void check_content(const mbedtls_x509_crt *c, int n_rdn, size_t name_len, int zero_len_value)
{
    CHECK(c->MBEDTLS_PRIVATE(own_buffer) == 1);
    CHECK(c->raw.p != NULL);
    CHECK(c->subject_raw.len == name_len);
    for (size_t k = 0; k < name_len; k++)
        CHECK(c->subject_raw.p[k] == 0x5a);
    const mbedtls_asn1_named_data *n = &c->subject;
    for (int i = 0; i < n_rdn; i++, n = n->next) {
        CHECK(n != NULL);
        CHECK(n->oid.len == 3 && n->oid.p[0] == 0x10 + i && n->oid.p[2] == 0x10 + i);
        const size_t vl = zero_len_value && i == 1 ? 0 : (size_t)(1 + 7 * i);
        CHECK(n->val.len == vl);
        for (size_t k = 0; k < vl; k++)
            CHECK(n->val.p[k] == 0x20 + i);
        CHECK(n->val.p != NULL);
    }
    CHECK(n == NULL);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "control") == 0) {
        /* The same candidates freed WITHOUT the fix: the process must end with a LeakSanitizer report (run.sh expects a
         * failure), so that a clean result of the real run means something. */
        for (int round = 0; round < 5; round++)
            model_x509_crt_free(build_like_idf(4, 99, 0));
        return 0;
    }

    /* The fix first: LeakSanitizer must find nothing after the candidates are freed. */
    const int shapes[][3] = { {1, 10, 0}, {2, 99, 0}, {4, 99, 0}, {4, 99, 1}, {10, 300, 1}, {1, 0, 0} };
    for (size_t s = 0; s < sizeof(shapes) / sizeof(shapes[0]); s++) {
        for (int round = 0; round < 50; round++) {
            mbedtls_x509_crt *c = build_like_idf(shapes[s][0], (size_t)shapes[s][1], shapes[s][2]);
            ekos_crt_own_in_one_block(c);
            if (round == 0)
                check_content(c, shapes[s][0], (size_t)shapes[s][1], shapes[s][2]);
            model_x509_crt_free(c);
        }
    }
    CHECK(__lsan_do_recoverable_leak_check() == 0);

    /* A parsed certificate (raw.p set) is not touched. */
    {
        mbedtls_x509_crt c = { 0 };
        unsigned char der[4] = { 1, 2, 3, 4 };
        unsigned char name[2] = { 9, 9 };
        c.raw.p = der; c.raw.len = 4;
        c.subject_raw.p = name; c.subject_raw.len = 2;
        ekos_crt_own_in_one_block(&c);
        CHECK(c.raw.p == der && c.subject_raw.p == name && c.MBEDTLS_PRIVATE(own_buffer) == 0);
        ekos_crt_own_in_one_block(NULL);
    }
    CHECK(__lsan_do_recoverable_leak_check() == 0);

    if (failures == 0)
        printf("crt_candidate host test: ok\n");
    return failures != 0;
}
