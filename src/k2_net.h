#ifndef K2_NET_H
#define K2_NET_H
#include <stddef.h>
/* disk cache folder (created if missing). default ~/.cache/sigilo/sources */
void k2_cache_dir(const char *dir);
/* cache validity in seconds; <0 = never expires (default 3600) */
void k2_cache_ttl(int seconds);
/* downloads n URLs in bounded parallel (max_par, 1..16). checks disk cache (FNV-1a 64)
   before network. out[i] = malloc content (freed with k2_free) or NULL on failure.
   returns the number of successful URLs. from_cache[i]=1 if served from cache, 0 otherwise, -1 failure. */
int k2_fetch(const char **urls, int n, int max_par, char **out, size_t *out_len, int *from_cache);
/* stats of the last k2_fetch */
int k2_fetch_cached(void);
int k2_fetch_network(void);
int k2_fetch_failed(void);
#endif
