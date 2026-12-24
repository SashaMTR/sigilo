#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "k2.h"
static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static char *readfile(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(sz + 1); fread(b, 1, sz, f); b[sz] = 0; fclose(f); *n = sz; return b;
}
int main(int argc, char **argv) {
    int iters = argc > 2 ? atoi(argv[2]) : 100;
    size_t n; char *body = readfile(argv[1], &n);
    if (!body) { perror(argv[1]); return 1; }
    double t0 = now(); int apps = 0;
    for (int i = 0; i < iters; i++) { char *dec = k2_decode_any(body, n); apps = k2_repo_parse(dec, strlen(dec)); k2_free(dec); }
    double dt = (now() - t0) / iters * 1000.0;
    printf("%s: %d apps, %.3f ms/parse, %d apps chargees\n", argv[1], apps, dt, k2_repo_apps());
    return 0;
}
