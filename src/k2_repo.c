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

static K2App *apps; static int n_apps, cap_apps;
static char *r_name, *r_id, *r_sub, *r_desc, *r_web, *r_icon, *r_header, *r_tint;
static char *arena; static size_t arena_used, arena_cap;

static char *aalloc(size_t len) {
    if (!arena || arena_used + len > arena_cap) abort();
    char *r = arena + arena_used;
    arena_used += len;
    return r;
}

/* strings live in one arena owned by the repo; xown/xdup kept for call sites */
static char *xown(char *r) { return r; }

static char *xdup(const char *s) {
    if (!s) return NULL;
    size_t l = strlen(s) + 1;
    char *r = aalloc(l);
    memcpy(r, s, l);
    return r;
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

static char *jstr2(const char *p, const char *e, const char **end) {
    if (!p) return NULL;
    p = skip_ws(p, e);
    if (p >= e || *p != '"') return NULL;
    p++;
    const char *q = p;
    while (q < e && *q != '"' && *q != '\\') q++;
    if (q < e && *q == '"') {
        if (end) *end = q + 1;
        size_t len = (size_t)(q - p);
        char *out = aalloc(len + 1);
        memcpy(out, p, len);
        out[len] = 0;
        return out;
    }
    const char *r = p;
    while (r < e && *r != '"') { if (*r == '\\' && r + 1 < e) r += 2; else r++; }
    const char *vend = (r < e && *r == '"') ? r + 1 : r;
    char *out = aalloc((size_t)(r - p) + 1);
    size_t n = 0;
    while (p < r) {
        char c = *p++;
        if (c == '\\' && p < r) {
            char x = *p++;
            if (x == 'n') c = '\n'; else if (x == 't') c = '\t'; else if (x == 'r') c = '\r';
            else if (x == 'b') c = '\b'; else if (x == 'f') c = '\f'; else if (x == 'u') {
                if (p + 4 > r) { p = r; break; }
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
        out[n++] = c;
    }
    out[n] = 0;
    if (end) *end = vend;
    return out;
}

static char *jstr(const char *p, const char *e) {
    return jstr2(p, e, NULL);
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

static int key_is(const char *k, size_t kl, const char *lit) {
    size_t n = strlen(lit);
    return kl == n && memcmp(k, lit, kl) == 0;
}

/* reads "key": value and returns the value start; NULL if malformed */
static const char *read_key(const char *p, const char *e, const char **kp, size_t *kl) {
    p = skip_ws(p, e);
    if (p >= e || *p != '"') return NULL;
    const char *k = p + 1, *q = k;
    while (q < e && *q != '"') { if (*q == '\\') q++; q++; }
    if (q >= e) return NULL;
    *kp = k; *kl = (size_t)(q - k);
    q = skip_ws(q + 1, e);
    if (q >= e || *q != ':') return NULL;
    return skip_ws(q + 1, e);
}

static const char *parse_app(K2App *a, const char *s, const char *e) {
    memset(a, 0, sizeof(*a));
    char *dev_name = NULL, *v_version = NULL, *v_date = NULL, *v_build = NULL;
    char *v_vdesc = NULL, *v_dl = NULL, *v_size = NULL;
    const char *p = skip_ws(s, e);
    if (p < e && *p == '{') p++;
    while (p < e) {
        p = skip_ws(p, e);
        if (p >= e || *p == '}') break;
        if (*p == ',') { p++; continue; }
        const char *kp; size_t kl;
        const char *v = read_key(p, e, &kp, &kl);
        if (!v) break;
        const char *vend = NULL;
        if (key_is(kp, kl, "name")) a->name = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "bundleIdentifier")) a->bundle_id = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "developerName")) dev_name = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "developer")) a->developer = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "subtitle")) a->subtitle = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "localizedDescription")) a->desc = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "iconURL")) a->icon_url = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "category")) a->category = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "version")) a->version = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "versionDate")) a->date = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "versionDescription")) a->vdesc = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "downloadURL")) a->download_url = xown(jstr2(v, e, &vend));
        else if (key_is(kp, kl, "versions")) {
            if (*v == '[') {
                const char *ve; const char *vp = next_elem(v + 1, e, &ve);
                if (vp && *vp == '{') {
                    v_version = xown(field(vp, ve, "version"));
                    v_date = xown(field(vp, ve, "date"));
                    v_build = xown(field(vp, ve, "buildVersion"));
                    v_vdesc = xown(field(vp, ve, "localizedDescription"));
                    v_dl = xown(field(vp, ve, "downloadURL"));
                    const char *sv = find_key(vp, ve, "size");
                    if (sv) v_size = jstr(sv, ve);
                }
            }
        }
        p = vend ? vend : skip_value(v, e);
    }
    if (dev_name) a->developer = dev_name;
    if (v_version) a->version = v_version;
    if (v_date) a->date = v_date;
    if (v_build) a->build = v_build;
    if (v_vdesc) { a->vdesc = v_vdesc; if (!a->desc) a->desc = v_vdesc; }
    if (v_dl) a->download_url = v_dl;
    if (v_size) a->size = atoll(v_size);
    if (!a->version) a->version = xdup("0");
    return (p < e && *p == '}') ? p + 1 : p;
}

void k2_repo_clear(void) {
    free(apps); apps = NULL; n_apps = cap_apps = 0;
    free(arena); arena = NULL; arena_used = arena_cap = 0;
    r_name = r_id = r_sub = r_desc = r_web = r_icon = r_header = r_tint = NULL;
}

int k2_repo_parse(const char *json, size_t n) {
    if (!json || !n) return 0;
    const char *s = json, *e = json + n;
    k2_repo_clear();
    arena_cap = n * 2 + 4096;
    arena = malloc(arena_cap);
    if (!arena) abort();
    arena_used = 0;
    r_name = xown(field(s, e, "name")); r_id = xown(field(s, e, "identifier"));
    r_sub = xown(field(s, e, "subtitle")); r_desc = xown(field(s, e, "description"));
    r_web = xown(field(s, e, "website")); r_icon = xown(field(s, e, "iconURL"));
    r_header = xown(field(s, e, "headerURL")); r_tint = xown(field(s, e, "tintColor"));
    const char *ap = find_key(s, e, "apps");
    if (!ap || *ap != '[') { k2_repo_clear(); return 0; }
    const char *p = ap + 1;
    while (p < e) {
        p = skip_ws(p, e);
        if (p >= e) break;
        if (*p == ',') { p++; continue; }
        if (*p == ']') break;
        if (*p == '{') {
            if (n_apps == cap_apps) {
                cap_apps = cap_apps ? cap_apps * 2 : 64;
                K2App *na = realloc(apps, sizeof(K2App) * (size_t)cap_apps);
                if (!na) abort();
                apps = na;
            }
            p = parse_app(&apps[n_apps], p, e); n_apps++;
        } else {
            p = skip_value(p, e);
        }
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
