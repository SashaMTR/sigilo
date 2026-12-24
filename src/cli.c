#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "k2.h"
#include "k2_net.h"

static double ms_since(struct timespec a) {
    struct timespec b; clock_gettime(CLOCK_MONOTONIC, &b);
    return (double)(b.tv_sec - a.tv_sec) * 1000.0 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
}

static char *dup_range(const char *s, const char *e) {
    return s && e && e >= s ? strndup(s, (size_t)(e - s)) : NULL;
}

/* reads a sources.json [[{"name":"X","url":"Y"}],...] without a JSON library */
static int load_sources_file(const char *path, char ***names, char ***urls) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return 0; }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return 0; }
    buf[n] = 0; fclose(f);
    int cap = 8, c = 0;
    char **nm = calloc((size_t)cap, sizeof(char *));
    char **ur = calloc((size_t)cap, sizeof(char *));
    if (!nm || !ur) { free(buf); free(nm); free(ur); return 0; }
    const char *p = buf;
    while ((p = strstr(p, "\"url\""))) {
        const char *c1 = strchr(p, ':'); if (!c1) break;
        const char *q1 = strchr(c1, '"'); if (!q1) break;
        const char *q2 = strchr(q1 + 1, '"'); if (!q2) break;
        const char *last = NULL, *scan = buf;
        while ((scan = strstr(scan, "\"name\"")) && scan < p) { last = scan; scan += 6; }
        char *name = strdup("source");
        if (last) {
            const char *nc = strchr(last, ':'); const char *nq = nc ? strchr(nc, '"') : NULL;
            const char *ne = nq ? strchr(nq + 1, '"') : NULL;
            if (nq && ne) { free(name); name = dup_range(nq + 1, ne); }
        }
        if (c == cap) {
            cap *= 2;
            char **t1 = realloc(nm, sizeof(char *) * (size_t)cap);
            char **t2 = realloc(ur, sizeof(char *) * (size_t)cap);
            if (!t1 || !t2) { free(name); break; }
            nm = t1; ur = t2;
        }
        nm[c] = name;
        ur[c] = dup_range(q1 + 1, q2);
        if (!ur[c]) { free(name); break; }
        c++;
        p = q2 + 1;
    }
    free(buf);
    *names = nm; *urls = ur;
    return c;
}

int main(int argc, char **argv) {
    const char *sources = argc > 1 ? argv[1] : "ios/sources.json";
    const char *query = argc > 2 ? argv[2] : NULL;
    char **names = NULL, **urls = NULL;
    int n = load_sources_file(sources, &names, &urls);
    if (!n) { fprintf(stderr, "sigilo: no source in %s\n", sources); return 1; }
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    char **out = calloc((size_t)n, sizeof(char *));
    size_t *lens = calloc((size_t)n, sizeof(size_t));
    int *cached = calloc((size_t)n, sizeof(int));
    const char **cu = malloc(sizeof(char *) * (size_t)n);
    for (int i = 0; i < n; i++) cu[i] = urls[i];
    int ok = k2_fetch(cu, n, 4, out, lens, cached);
    double t_fetch = ms_since(t0);
    int total_apps = 0, cap = 0, n_docs = 0;
    char **app_name = NULL, **app_bid = NULL, *joined = NULL;
    size_t joined_len = 0;
    double t_parse = 0;
    for (int i = 0; i < n; i++) {
        if (!out[i]) { fprintf(stderr, "sigilo: %s network/cache failure\n", names[i]); continue; }
        struct timespec tp; clock_gettime(CLOCK_MONOTONIC, &tp);
        char *dec = k2_decode_any(out[i], lens[i]);
        if (!dec) { fprintf(stderr, "sigilo: %s corps illisible\n", names[i]); k2_free(out[i]); continue; }
        int c = k2_repo_parse(dec, strlen(dec));
        k2_free(dec);
        if (n_docs + c > cap) {
            cap = n_docs + c + 64;
            app_name = realloc(app_name, sizeof(char *) * (size_t)cap);
            app_bid = realloc(app_bid, sizeof(char *) * (size_t)cap);
            if (!app_name || !app_bid) { k2_free(out[i]); break; }
        }
        for (int j = 0; j < c; j++) {
            const char *nm = k2_app_get(j, "name"), *bid = k2_app_get(j, "bundleIdentifier");
            const char *dev = k2_app_get(j, "developerName");
            if (!dev) dev = k2_app_get(j, "developer");
            if (!nm) nm = "?";
            if (!bid) bid = "";
            if (!dev) dev = "";
            app_name[n_docs] = strdup(nm);
            app_bid[n_docs] = strdup(bid);
            size_t add = strlen(nm) + strlen(bid) + strlen(dev) + 3;
            char *nj = realloc(joined, joined_len + add + 1);
            if (nj) {
                joined = nj;
                int w = snprintf(joined + joined_len, add + 1, "%s %s %s\n", nm, bid, dev);
                if (w > 0) joined_len += (size_t)w;
            }
            n_docs++;
        }
        total_apps += c;
        t_parse += ms_since(tp);
        k2_repo_clear();
        k2_free(out[i]);
    }
    double t_total = ms_since(t0);
    k2_search_init(joined, n_docs);
    if (query) {
        int *ids = malloc(sizeof(int) * (size_t)(n_docs ? n_docs : 1));
        int hits = k2_search(query, ids, n_docs);
        for (int i = 0; i < hits; i++) printf("%s\t%s\n", app_name[ids[i]], app_bid[ids[i]]);
        free(ids);
        fprintf(stderr, "%d result(s) for \"%s\"\n", hits, query);
    } else {
        for (int i = 0; i < n_docs; i++) printf("%s\t%s\n", app_name[i], app_bid[i]);
    }
    fprintf(stderr, "sources=%d ok=%d apps=%d fetch=%.1fms parse=%.1fms total=%.1fms cache=%d network=%d failures=%d\n",
            n, ok, total_apps, t_fetch, t_parse, t_total, k2_fetch_cached(), k2_fetch_network(), k2_fetch_failed());
    for (int i = 0; i < n_docs; i++) { free(app_name[i]); free(app_bid[i]); }
    free(app_name); free(app_bid); free(joined);
    for (int i = 0; i < n; i++) { free(names[i]); free(urls[i]); }
    free(names); free(urls); free(out); free(lens); free(cached); free(cu);
    return total_apps ? 0 : 1;
}
