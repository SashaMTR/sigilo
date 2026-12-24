// Verify a .p12 password with OpenSSL (custom sigilo code)
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <openssl/bio.h>
#include <openssl/pkcs12.h>
#include <openssl/err.h>
#include <openssl/provider.h>
#include <openssl/x509.h>
#include <openssl/evp.h>

static void take_err(char *err, size_t n, const char *prefix) {
    unsigned long e = ERR_get_error();
    if (!err || n == 0) return;
    if (e) {
        char buf[200]; ERR_error_string_n(e, buf, sizeof(buf));
        snprintf(err, n, "%s : %s", prefix, buf);
    } else {
        snprintf(err, n, "%s", prefix);
    }
    ERR_clear_error();
}

bool sig_p12_check(const char *file, const char *pass, char *err, size_t errlen) {
    if (err && errlen) err[0] = 0;
    OSSL_PROVIDER_load(NULL, "default");
    OSSL_PROVIDER_load(NULL, "legacy");
    ERR_clear_error();
    BIO *bio = BIO_new_file(file, "rb");
    if (!bio) { take_err(err, errlen, "Cannot open the .p12 file"); return false; }
    PKCS12 *p12 = d2i_PKCS12_bio(bio, NULL);
    BIO_free(bio);
    if (!p12) { take_err(err, errlen, "Invalid or unreadable .p12 file"); return false; }
    bool ok = false;
    if (PKCS12_verify_mac(p12, NULL, 0) == 1) ok = true;
    if (!ok && PKCS12_verify_mac(p12, pass, -1) == 1) ok = true;
    if (!ok && pass && PKCS12_verify_mac(p12, pass, (int)strlen(pass)) == 1) ok = true;
    if (!ok) {
        // Some .p12 files have a missing or non-standard MAC: we attempt real decryption.
        EVP_PKEY *pkey = NULL; X509 *cert = NULL; STACK_OF(X509) *ca = NULL;
        ERR_clear_error();
        if (PKCS12_parse(p12, pass, &pkey, &cert, &ca) == 1 && (pkey || cert)) ok = true;
        if (pkey) EVP_PKEY_free(pkey);
        if (cert) X509_free(cert);
        if (ca) sk_X509_pop_free(ca, X509_free);
    }
    if (!ok) take_err(err, errlen, "Password rejected by the .p12 file");
    PKCS12_free(p12);
    return ok;
}
