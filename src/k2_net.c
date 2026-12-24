#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <curl/curl.h>
#include "k2_net.h"
#include "k2.h"

static char g_dir[512];
static int g_ttl = 3600;
static int g_cached, g_network, g_failed;

static uint64_t fnv1a(const char *s, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ULL; }
    return h;
}

static void ensure_dirs(const char *dir) {
    char tmp[512]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    }
    mkdir(tmp, 0755);
}

void k2_cache_dir(const char *dir) {
    if (!dir || !*dir) {
        const char *h = getenv("HOME");
        snprintf(g_dir, sizeof g_dir, "%s/.cache/sigilo/sources", h ? h : "/tmp");
    } else snprintf(g_dir, sizeof g_dir, "%s", dir);
    ensure_dirs(g_dir);
}
void k2_cache_ttl(int seconds) { g_ttl = seconds; }
int k2_fetch_cached(void) { return g_cached; }
int k2_fetch_network(void) { return g_network; }
int k2_fetch_failed(void) { return g_failed; }

static void cache_path(const char *url, char *out, size_t cap) {
    if (!g_dir[0]) k2_cache_dir(NULL);
    snprintf(out, cap, "%s/%016llx", g_dir, (unsigned long long)fnv1a(url, strlen(url)));
}

static char *cache_read(const char *url, size_t *len) {
    char p[600]; cache_path(url, p, sizeof p);
    struct stat st;
    if (stat(p, &st) != 0) return NULL;
    if (g_ttl == 0) return NULL;
    if (g_ttl > 0) {
        time_t now = time(NULL);
        if (now - st.st_mtime > g_ttl) return NULL;
    }
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    size_t sz = (size_t)st.st_size;
    char *b = malloc(sz + 1);
    if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, sz, f) != sz) { free(b); fclose(f); return NULL; }
    fclose(f); b[sz] = 0; *len = sz; return b;
}

static void cache_write(const char *url, const char *body, size_t len) {
    char p[600], t[620];
    cache_path(url, p, sizeof p);
    snprintf(t, sizeof t, "%s.tmp.%d", p, (int)getpid());
    FILE *f = fopen(t, "wb");
    if (!f) return;
    if (fwrite(body, 1, len, f) == len) { fclose(f); rename(t, p); }
    else { fclose(f); unlink(t); }
}

typedef struct { char *body; size_t len; int idx; } Job;
static size_t wr_cb(void *ptr, size_t sz, size_t nm, void *ud) {
    Job *j = ud; size_t add = sz * nm;
    char *nb = realloc(j->body, j->len + add + 1);
    if (!nb) return 0;
    j->body = nb; memcpy(j->body + j->len, ptr, add); j->len += add; j->body[j->len] = 0;
    return add;
}

int k2_fetch(const char **urls, int n, int max_par, char **out, size_t *out_len, int *from_cache) {
    g_cached = g_network = g_failed = 0;
    if (n <= 0) return 0;
    if (max_par < 1) max_par = 1;
    if (max_par > 16) max_par = 16;
    for (int i = 0; i < n; i++) { if (out) out[i] = NULL; if (out_len) out_len[i] = 0; if (from_cache) from_cache[i] = -1; }
    int todo[4096];
    if (n > 4096) return 0;
    int nt = 0;
    for (int i = 0; i < n; i++) {
        if (!urls[i]) { g_failed++; continue; }
        size_t l = 0; char *b = cache_read(urls[i], &l);
        if (b) {
            if (out) out[i] = b; else k2_free(b);
            if (out_len) out_len[i] = l;
            if (from_cache) from_cache[i] = 1;
            g_cached++;
        } else todo[nt++] = i;
    }
    if (!nt) return g_cached;
    CURLM *m = curl_multi_init();
    if (!m) { g_failed += nt; return g_cached; }
    struct { CURL *e; Job *j; int idx; } active[16];
    for (int i = 0; i < 16; i++) active[i].e = NULL;
    int launched = 0, done = 0, ok = 0;
    while (launched < nt || done < launched) {
        int act = 0;
        for (int i = 0; i < max_par; i++) if (active[i].e) act++;
        while (act < max_par && launched < nt) {
            int slot = -1;
            for (int i = 0; i < max_par; i++) if (!active[i].e) { slot = i; break; }
            if (slot < 0) break;
            int idx = todo[launched];
            CURL *e = curl_easy_init();
            if (!e) { launched++; done++; g_failed++; continue; }
            Job *j = calloc(1, sizeof *j); j->idx = idx;
            curl_easy_setopt(e, CURLOPT_URL, urls[idx]);
            curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, wr_cb);
            curl_easy_setopt(e, CURLOPT_WRITEDATA, j);
            curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(e, CURLOPT_MAXREDIRS, 5L);
            curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(e, CURLOPT_TIMEOUT, 30L);
            curl_easy_setopt(e, CURLOPT_USERAGENT, "sigilo/0.1");
            curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
            curl_multi_add_handle(m, e);
            active[slot].e = e; active[slot].j = j; active[slot].idx = idx;
            launched++; act++;
        }
        int running = 0;
        curl_multi_perform(m, &running);
        int msgs = 0; CURLMsg *msg;
        while ((msg = curl_multi_info_read(m, &msgs))) {
            if (msg->msg != CURLMSG_DONE) continue;
            CURL *e = msg->easy_handle;
            int slot = -1;
            for (int i = 0; i < max_par; i++) if (active[i].e == e) { slot = i; break; }
            if (slot < 0) continue;
            Job *j = active[slot].j; int idx = j->idx;
            long code = 0; curl_easy_getinfo(e, CURLINFO_RESPONSE_CODE, &code);
            if (msg->data.result == CURLE_OK && code >= 200 && code < 300 && j->body) {
                if (out) out[idx] = j->body; else k2_free(j->body);
                if (out_len) out_len[idx] = j->len;
                if (from_cache) from_cache[idx] = 0;
                cache_write(urls[idx], j->body, j->len);
                g_network++; ok++;
            } else {
                if (j->body) free(j->body);
                g_failed++;
            }
            free(j);
            curl_multi_remove_handle(m, e); curl_easy_cleanup(e);
            active[slot].e = NULL; done++;
        }
        if (running) curl_multi_poll(m, NULL, 0, 1000, NULL);
        else if (launched < nt || done < launched) curl_multi_poll(m, NULL, 0, 10, NULL);
    }
    curl_multi_cleanup(m);
    return g_cached + ok;
}
