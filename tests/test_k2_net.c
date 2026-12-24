#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "k2.h"
#include "k2_net.h"
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s DIR TTL URL...\n", argv[0]); return 2; }
    const char *dir = argv[1]; int ttl = atoi(argv[2]);
    int n = argc - 3, fails = 0;
    k2_cache_dir(dir); k2_cache_ttl(ttl);
    char **out = calloc(n, sizeof *out); size_t *lens = calloc(n, sizeof *lens); int *fc = calloc(n, sizeof *fc);
    int ok = k2_fetch((const char **)(argv + 3), n, 4, out, lens, fc);
    if (ok != n) { printf("FAIL: fetch %d/%d\n", ok, n); fails++; } else printf("ok: parallel fetch %d URLs\n", n);
    if (k2_fetch_network() != n || k2_fetch_cached() != 0) { printf("FAIL: first fetch must be network\n"); fails++; } else printf("ok: first fetch = network\n");
    for (int i = 0; i < n; i++) if (!out[i] || !strstr(out[i], "sigilo-test")) { printf("FAIL: contenu [%d]\n", i); fails++; }
    for (int i = 0; i < n; i++) k2_free(out[i]);
    memset(out, 0, n * sizeof *out); memset(fc, 0, n * sizeof *fc);
    ok = k2_fetch((const char **)(argv + 3), n, 4, out, lens, fc);
    if (ok != n || k2_fetch_cached() != n || k2_fetch_network() != 0) { printf("FAIL: second fetch must come from cache (ok=%d cached=%d net=%d)\n", ok, k2_fetch_cached(), k2_fetch_network()); fails++; }
    else printf("ok: second fetch = disk cache (%d)\n", k2_fetch_cached());
    for (int i = 0; i < n; i++) k2_free(out[i]);
    /* A failing URL must not break the batch */
    memset(out, 0, n * sizeof *out); memset(fc, 0, n * sizeof *fc);
    const char *bad[2] = { argv[3], "http://127.0.0.1:1/nope" };
    ok = k2_fetch(bad, 2, 4, out, lens, fc);
    if (ok != 1 || !out[0] || out[1] || k2_fetch_failed() != 1) { printf("FAIL: partial batch ok=%d failed=%d\n", ok, k2_fetch_failed()); fails++; }
    else printf("ok: isolated failure (1 ok, 1 failure)\n");
    for (int i = 0; i < 2; i++) k2_free(out[i]);
    printf(fails ? "%d FAILURE(S)\n" : "ALL OK\n", fails);
    return fails != 0;
}
