#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "k2.h"
#include "k2_net.h"
static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s [--ttl N] [--dir D] URL...\n", argv[0]); return 2; }
    const char *dir = NULL; int ttl = 3600, first = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--ttl") && i + 1 < argc) { ttl = atoi(argv[++i]); continue; }
        if (!strcmp(argv[i], "--dir") && i + 1 < argc) { dir = argv[++i]; continue; }
        first = i; break;
    }
    int n = argc - first;
    if (n <= 0) return 2;
    k2_cache_dir(dir); k2_cache_ttl(ttl);
    char **out = calloc(n, sizeof *out);
    size_t *lens = calloc(n, sizeof *lens);
    int *fc = calloc(n, sizeof *fc);
    double t0 = now();
    int ok = k2_fetch((const char **)(argv + first), n, 4, out, lens, fc);
    double dt = (now() - t0) * 1000.0;
    printf("fetch %d/%d in %.1f ms (cache=%d network=%d failed=%d)\n", ok, n, dt, k2_fetch_cached(), k2_fetch_network(), k2_fetch_failed());
    for (int i = 0; i < n; i++) {
        if (!out[i]) { printf("  [%d] FAILED %s\n", i, argv[first + i]); continue; }
        double p0 = now();
        char *dec = k2_decode_any(out[i], lens[i]);
        int apps = dec ? k2_repo_parse(dec, strlen(dec)) : 0;
        double pdt = (now() - p0) * 1000.0;
        printf("  [%d] %s : %zu bytes (%s), decode+parse %.2f ms, %d apps\n", i, argv[first + i], lens[i], fc[i] == 1 ? "cache" : "network", pdt, apps);
        k2_free(dec);
    }
    for (int i = 0; i < n; i++) k2_free(out[i]);
    free(out); free(lens); free(fc);
    return ok != n;
}
