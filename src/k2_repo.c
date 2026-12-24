#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "k2.h"

typedef struct {
    char *name, *bundle_id, *developer, *subtitle, *desc, *icon_url;
    char *version, *build, *date, *vdesc, *download_url, *category;
    long long size;
} K2App;

static K2App *apps; static int n_apps;
static char *r_name, *r_id, *r_sub, *r_desc, *r_web, *r_icon, *r_header, *r_tint;
static char **strs; static int n_strs, cap_strs;

static char *xdup(const char *s) {
    if (!s) return NULL;
    char *r = strdup(s); if (!r) abort();
    if (n_strs == cap_strs) {
        cap_strs = cap_strs ? cap_strs * 2 : 256;
        strs = realloc(strs, sizeof(char *) * cap_strs); if (!strs) abort();
    }
    strs[n_strs++] = r; return r;
}

static int isws(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
static const char *skip_ws(const char *p, const char *e) { while (p < e && isws(*p)) p++; return p; }

static const char *find_key(const char *p, const char *e, const char *key) {
    size_t kl = strlen(key);
    for (const char *q = p; q + kl + 3 <= e; q++) {
        if (*q == '"' && memcmp(q + 1, key, kl) == 0 && q[1 + kl] == '"') {
            const char *r = skip_ws(q + kl + 2, e);
            if (r < e && *r == ':') return skip_ws(r + 1, e);
        }
    }
    return NULL;
}

static char *jstr(const char *p, const char *e) {
    if (!p) return NULL;
    p = skip_ws(p, e);
    if (p >= e || *p != '"') return NULL;
    p++;
    size_t cap = 64, n = 0; char *out = malloc(cap); if (!out) abort();
    while (p < e && *p != '"') {
        char c = *p++;
        if (c == '\\' && p < e) {
            char x = *p++;
            if (x == 'n') c = '\n'; else if (x == 't') c = '\t'; else if (x == 'r') c = '\r';
            else if (x == 'b') c = '\b'; else if (x == 'f') c = '\f'; else if (x == 'u') {
                if (p + 4 > e) { p = e; break; }
                unsigned v = 0;
                for (int i = 0; i < 4; i++) {
                    char h = p[i]; v <<= 4;
                    if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
                }
                p += 4; c = v < 0x80 ? (char)v : '?';
            } else c = x;
        }
        if (n + 2 > cap) { cap *= 2; out = realloc(out, cap); if (!out) abort(); }
        out[n++] = c;
    }
    out[n] = 0;
    return out;
}

static char *field(const char *p, const char *e, const char *key) {
    const char *v = find_key(p, e, key);
    return v ? jstr(v, e) : NULL;
}

static const char *skip_value(const char *p, const char *e) {
    p = skip_ws(p, e);
    if (p >= e) return e;
    if (*p == '"') { p++; while (p < e && *p != '"') { if (*p == '\\') p++; p++; } return p < e ? p + 1 : e; }
    if (*p == '{' || *p == '[') {
        char oc = *p, cc = oc == '{' ? '}' : ']'; int depth = 0, instr = 0;
        for (const char *q = p; q < e; q++) {
            if (instr) { if (*q == '\\') q++; else if (*q == '"') instr = 0; continue; }
            if (*q == '"') instr = 1;
            else if (*q == oc) depth++;
            else if (*q == cc) { if (--depth == 0) return q + 1; }
        }
        return e;
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

static const char *next_elem(const char *p, const char *e, const char **out_e) {
    p = skip_ws(p, e);
    if (p >= e) return NULL;
    if (*p == ',') p = skip_ws(p + 1, e);
    if (p >= e) return NULL;
    *out_e = skip_value(p, e);
    return p;
}

static void parse_app(K2App *a, const char *s, const char *e) {
    memset(a, 0, sizeof(*a));
    a->name = xdup(field(s, e, "name"));
    a->bundle_id = xdup(field(s, e, "bundleIdentifier"));
    a->developer = xdup(field(s, e, "developerName"));
    if (!a->developer) a->developer = xdup(field(s, e, "developer"));
    a->subtitle = xdup(field(s, e, "subtitle"));
    a->desc = xdup(field(s, e, "localizedDescription"));
    a->icon_url = xdup(field(s, e, "iconURL"));
    a->category = xdup(field(s, e, "category"));
    a->version = xdup(field(s, e, "version"));
    a->date = xdup(field(s, e, "versionDate"));
    a->vdesc = xdup(field(s, e, "versionDescription"));
    a->download_url = xdup(field(s, e, "downloadURL"));
    const char *vs = find_key(s, e, "versions");
    if (vs && *vs == '[') {
        const char *ve; const char *vp = next_elem(vs + 1, e, &ve);
        if (vp && *vp == '{') {
            char *v = field(vp, ve, "version"), *d = field(vp, ve, "date"), *bd = field(vp, ve, "buildVersion");
            char *vd = field(vp, ve, "localizedDescription"), *du = field(vp, ve, "downloadURL");
            if (v) a->version = xdup(v);
            if (d) a->date = xdup(d);
            if (bd) a->build = xdup(bd);
            if (vd) a->vdesc = xdup(vd);
            if (du) a->download_url = xdup(du);
            const char *sv = find_key(vp, ve, "size");
            if (sv) { char *tmp = jstr(sv, ve); if (tmp) { a->size = atoll(tmp); free(tmp); } }
        }
    }
    if (!a->version) a->version = xdup("0");
}

void k2_repo_clear(void) {
    free(apps); apps = NULL; n_apps = 0;
    for (int i = 0; i < n_strs; i++) free(strs[i]);
    free(strs); strs = NULL; n_strs = cap_strs = 0;
    r_name = r_id = r_sub = r_desc = r_web = r_icon = r_header = r_tint = NULL;
}

int k2_repo_parse(const char *json, size_t n) {
    if (!json || !n) return 0;
    const char *s = json, *e = json + n;
    k2_repo_clear();
    r_name = xdup(field(s, e, "name")); r_id = xdup(field(s, e, "identifier"));
    r_sub = xdup(field(s, e, "subtitle")); r_desc = xdup(field(s, e, "description"));
    r_web = xdup(field(s, e, "website")); r_icon = xdup(field(s, e, "iconURL"));
    r_header = xdup(field(s, e, "headerURL")); r_tint = xdup(field(s, e, "tintColor"));
    const char *ap = find_key(s, e, "apps");
    if (!ap || *ap != '[') { k2_repo_clear(); return 0; }
    const char *p = ap + 1;
    while (p < e) {
        const char *oe; const char *el = next_elem(p, e, &oe);
        if (!el) break;
        if (*el == '{') {
            K2App *na = realloc(apps, sizeof(K2App) * (size_t)(n_apps + 1));
            if (!na) abort();
            apps = na;
            parse_app(&apps[n_apps], el, oe); n_apps++;
        }
        p = oe;
        p = skip_ws(p, e);
        if (p < e && *p == ',') p++;
        else if (p >= e || *p == ']') break;
    }
    if (!n_apps) { k2_repo_clear(); return 0; }
    return n_apps;
}

int k2_repo_apps(void) { return n_apps; }

const char *k2_repo_field(const char *key) {
    if (!strcmp(key, "name")) return r_name;
    if (!strcmp(key, "identifier")) return r_id;
    if (!strcmp(key, "subtitle")) return r_sub;
    if (!strcmp(key, "description")) return r_desc;
    if (!strcmp(key, "website")) return r_web;
    if (!strcmp(key, "iconURL")) return r_icon;
    if (!strcmp(key, "headerURL")) return r_header;
    if (!strcmp(key, "tintColor")) return r_tint;
    return NULL;
}

const char *k2_app_get(int i, const char *key) {
    if (i < 0 || i >= n_apps) return NULL;
    K2App *a = &apps[i];
    if (!strcmp(key, "name")) return a->name;
    if (!strcmp(key, "bundleIdentifier")) return a->bundle_id;
    if (!strcmp(key, "developerName")) return a->developer;
    if (!strcmp(key, "subtitle")) return a->subtitle;
    if (!strcmp(key, "localizedDescription")) return a->desc;
    if (!strcmp(key, "iconURL")) return a->icon_url;
    if (!strcmp(key, "category")) return a->category;
    if (!strcmp(key, "version")) return a->version;
    if (!strcmp(key, "size")) { static char sb[24]; snprintf(sb, sizeof sb, "%lld", a->size); return sb; }
    if (!strcmp(key, "buildVersion")) return a->build;
    if (!strcmp(key, "versionDate")) return a->date;
    if (!strcmp(key, "versionDescription")) return a->vdesc;
    if (!strcmp(key, "downloadURL")) return a->download_url;
    return NULL;
}
