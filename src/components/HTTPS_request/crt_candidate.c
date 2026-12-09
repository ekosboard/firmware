#include "crt_candidate.h"

#include <stdlib.h>
#include <string.h>

/* Moves what b->p points to (a block of its own) into the shared block at *w, and frees it. */
static void move_into(mbedtls_asn1_buf *b, unsigned char **w)
{
    if (b->p != NULL)
    {
        memcpy(*w, b->p, b->len);
        free(b->p);
    }
    b->p = *w;
    *w += b->len;
}

void ekos_crt_own_in_one_block(mbedtls_x509_crt *crt)
{
    if (crt == NULL || crt->raw.p != NULL)
        return;     /* a parsed certificate owns its DER: not one of the IDF candidates */

    size_t total = crt->subject_raw.len;
    for (const mbedtls_asn1_named_data *n = &crt->subject; n != NULL; n = n->next)
        total += n->oid.len + n->val.len;

    unsigned char *block = malloc(total + 1);
    if (block == NULL)
        return;

    unsigned char *w = block;
    move_into(&crt->subject_raw, &w);
    for (mbedtls_asn1_named_data *n = &crt->subject; n != NULL; n = n->next)
    {
        move_into(&n->oid, &w);
        move_into(&n->val, &w);
    }

    crt->raw.p = block;
    crt->raw.len = total;
    crt->MBEDTLS_PRIVATE(own_buffer) = 1;
}
