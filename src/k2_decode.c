#include <stdlib.h>
#include <string.h>
#include "k2.h"
#include "esign_key.h"

static int ws(unsigned char c) { return c == 32 || c == 10 || c == 13 || c == 9; }

static int b64v(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

/* flexible base64 (ignores whitespace, accepts -_). returns malloc buffer or NULL if no valid char. */
static char *b64dec(const char *s, size_t n, size_t *out_n) {
    unsigned char *raw = malloc(n / 4 * 3 + 4);
    if (!raw) return NULL;
    int acc = 0, bits = 0;
    size_t o = 0;
    int seen = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '=') break;
        int v = b64v(c);
        if (v < 0) {
            if (ws(c)) continue;
            free(raw); return NULL;
        }
        seen = 1;
        acc = (acc << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; raw[o++] = (unsigned char)(acc >> bits); acc &= (1 << bits) - 1; }
    }
    raw[o] = 0;
    if (!seen) { free(raw); return NULL; }
    if (out_n) *out_n = o;
    return (char *)raw;
}

/* replaces the [K$]/[M$] delimiters with newlines */
static void delimiters_to_newlines(char *s) {
    size_t r = 0, w = 0, n = strlen(s);
    while (r < n) {
        if (r + 3 <= n && s[r] == '[' && (s[r + 1] == 'K' || s[r + 1] == 'M') && s[r + 2] == '$' && r + 4 <= n && s[r + 3] == ']') {
            s[w++] = '\n'; r += 4;
        } else s[w++] = s[r++];
    }
    s[w] = 0;
}

char *k2_decode_any(const char *body, size_t n) {
    while (n && ws((unsigned char)body[0])) { body++; n--; }
    while (n && ws((unsigned char)body[n - 1])) n--;
    if (!n) return NULL;

    if (n > 7 && memcmp(body, "source[", 7) == 0) {
        const char *cl = memchr(body + 7, ']', n - 7);
        if (!cl) return NULL;
        size_t blen = (size_t)(cl - (body + 7));
        size_t rn = 0;
        char *raw = b64dec(body + 7, blen, &rn);
        if (!raw) return NULL;
        for (size_t i = 0; i < rn; i++)
            raw[i] = (char)((unsigned char)raw[i] ^ k2_esign_key[i % K2_ESIGN_KEY_LEN]);
        raw[rn] = 0;
        return raw;
    }

    /* JSON or plain text: copy */
    if (body[0] == '{' || body[0] == '[' || body[0] == '<') {
        char *out = malloc(n + 1);
        if (!out) return NULL;
        memcpy(out, body, n); out[n] = 0;
        return out;
    }

    /* try base64 (encoded source or list of URLs [K$]/[M$]) */
    size_t dn = 0;
    char *dec = b64dec(body, n, &dn);
    if (dec) {
        char *t = realloc(dec, dn + 1);
        if (!t) { free(dec); return NULL; }
        dec = t; dec[dn] = 0;
        delimiters_to_newlines(dec);
        return dec;
    }

    char *out = malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, body, n); out[n] = 0;
    return out;
}

void k2_free(void *p) { free(p); }
