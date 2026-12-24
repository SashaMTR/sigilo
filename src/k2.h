#ifndef K2_H
#define K2_H
#include <stddef.h>
typedef struct { const char *p; size_t n; } K2Slice;
/* decodes a source body (direct JSON, plain base64, eSign source[...], or [K$]/[M$]).
   writes up to 'max' URLs into out (pointers to a malloc buffer freed with k2_free). */
char *k2_decode_any(const char *body, size_t n);
void k2_free(void *p);
/* parses a repo JSON (AltStore v1/v2, Feather) -> number of apps. access via k2_app/has. */
int k2_repo_parse(const char *json, size_t n);
void k2_repo_clear(void);
int k2_repo_apps(void);
const char *k2_repo_field(const char *key);
const char *k2_app_get(int i, const char *key);
/* search index (docs = text per app, separated by \n); returns number of hits, writes ids. */
int k2_search_init(const char *docs, int n_docs);
int k2_search(const char *q, int *out_ids, int max);
int k2_search_count(const char *q);
#endif
