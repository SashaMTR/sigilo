#include <stdlib.h>
#include <string.h>
#include "k2.h"

/* search index: docs separated by '\n', ASCII case-insensitive, terms separated by spaces (AND). */
static char *low;
static size_t low_n;
static int n_docs;
static int *doc_off;

static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int k2_search_init(const char *docs, int nd) {
    free(low); free(doc_off); low = NULL; doc_off = NULL; n_docs = 0; low_n = 0;
    if (!docs || nd <= 0) return 0;
    size_t n = strlen(docs);
    low = malloc(n + 1);
    doc_off = malloc(sizeof(int) * (size_t)(nd + 1));
    if (!low || !doc_off) { free(low); free(doc_off); low = NULL; doc_off = NULL; return 0; }
    int d = 0;
    doc_off[d++] = 0;
    for (size_t i = 0; i < n; i++) {
        low[i] = (char)lc((unsigned char)docs[i]);
        if (docs[i] == '\n' && d < nd) doc_off[d++] = (int)(i + 1);
    }
    low[n] = 0;
    n_docs = nd; low_n = n;
    return n_docs;
}

static int has(const char *h, size_t hn, const char *neg, size_t nn) {
    if (nn > hn) return 0;
    for (size_t i = 0; i + nn <= hn; i++)
        if (h[i] == neg[0] && memcmp(h + i, neg, nn) == 0) return 1;
    return 0;
}

int k2_search(const char *q, int *out_ids, int max) {
    if (!low || !q || !out_ids || max <= 0) return 0;
    char terms[16][64]; int nt = 0;
    size_t qn = strlen(q);
    size_t i = 0;
    while (i < qn && nt < 16) {
        while (i < qn && (q[i] == ' ' || q[i] == '\t')) i++;
        size_t s = i;
        while (i < qn && q[i] != ' ' && q[i] != '\t') i++;
        size_t l = i - s;
        if (!l) break;
        if (l > 63) l = 63;
        for (size_t k = 0; k < l; k++) terms[nt][k] = (char)lc((unsigned char)q[s + k]);
        terms[nt][l] = 0; nt++;
    }
    if (!nt) return 0;
    int hits = 0;
    for (int d = 0; d < n_docs && hits < max; d++) {
        const char *h = low + doc_off[d];
        size_t hn = (size_t)((d + 1 < n_docs ? doc_off[d + 1] - 1 : (int)low_n) - doc_off[d]);
        int ok = 1;
        for (int t = 0; t < nt && ok; t++)
            if (!has(h, hn, terms[t], strlen(terms[t]))) ok = 0;
        if (ok) out_ids[hits++] = d;
    }
    return hits;
}
