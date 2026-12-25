#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "k2.h"

typedef struct {
    char *name, *bundle_id, *developer, *subtitle, *desc, *icon_url;
    char *version, *build, *date, *vdesc, *download_url, *category;
    char *screenshots;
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

static char *jstr2(const char *p, const char *e, const char **end) {
    if (!p) return NULL;
    p = skip_ws(p, e);
    if (p >= e || *p != '"') return NULL;
    p++;
    const char *q = memchr(p, '"', (size_t)(e - p));
    if (q && !memchr(p, '\\', (size_t)(q - p))) {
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

/* p points just after the opening quote; returns just after the closing quote */
static const char *skip_string_end(const char *p, const char *e) {
    for (;;) {
        const char *q = memchr(p, '"', (size_t)(e - p));
        if (!q) return e;
        const char *b = q;
        while (b > p && b[-1] == '\\') b--;
        if (((size_t)(q - b) & 1) == 0) return q + 1;
        p = q + 1;
    }
}

/* p is inside an array (depth 1); returns just after its closing ']' */
static const char *skip_to_array_end(const char *p, const char *e) {
    int depth = 1;
    while (p < e) {
        char c = *p;
        if (c == '"') { p = skip_string_end(p + 1, e); continue; }
        if (c == '[') depth++;
        else if (c == ']' && --depth == 0) return p + 1;
        p++;
    }
    return e;
}

static const char *skip_value(const char *p, const char *e) {
    p = skip_ws(p, e);
    if (p >= e) return e;
    if (*p == '"') return skip_string_end(p + 1, e);
    if (*p == '{' || *p == '[') {
        char oc = *p, cc = oc == '{' ? '}' : ']'; int depth = 0;
        for (const char *q = p; q < e; ) {
            char c = *q;
            if (c == '"') { q = skip_string_end(q + 1, e); continue; }
            if (c == oc) depth++;
            else if (c == cc && --depth == 0) return q + 1;
            q++;
        }
        return e;
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

/* reads "key": value and returns the value start; NULL if malformed */
static const char *read_key(const char *p, const char *e, const char **kp, size_t *kl) {
    p = skip_ws(p, e);
    if (p >= e || *p != '"') return NULL;
    const char *k = p + 1, *q = k;
    for (;;) {
        q = memchr(q, '"', (size_t)(e - q));
        if (!q) return NULL;
        const char *b = q;
        while (b > k && b[-1] == '\\') b--;
        if (((size_t)(q - b) & 1) == 0) break;
        q++;
    }
    *kp = k; *kl = (size_t)(q - k);
    q = skip_ws(q + 1, e);
    if (q >= e || *q != ':') return NULL;
    return skip_ws(q + 1, e);
}

/* Joins screenshot URLs of an array (strings or objects with imageURL/url/image) with newlines. */
static char *parse_screens(const char *v, const char *e) {
    const char *p = skip_ws(v, e);
    if (p >= e || *p != '[') return NULL;
    p++;
    const char *ptrs[32]; size_t lens[32]; int n = 0; size_t total = 0;
    while (p < e && n < 32) {
        p = skip_ws(p, e);
        if (p >= e || *p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p == '"') {
            const char *end = NULL;
            char *s = xown(jstr2(p, e, &end));
            if (s && *s) { ptrs[n] = s; lens[n] = strlen(s); total += lens[n] + 1; n++; }
            p = end ? end : skip_value(p, e);
        } else if (*p == '{') {
            const char *q = p + 1;
            char *found = NULL;
            while (q < e) {
                q = skip_ws(q, e);
                if (q >= e) break;
                if (*q == '}') { q++; break; }
                if (*q == ',') { q++; continue; }
                const char *kp; size_t kl;
                const char *vv = read_key(q, e, &kp, &kl);
                if (!vv) { q = e; break; }
                if ((kl == 8 && memcmp(kp, "imageURL", 8) == 0) ||
                    (kl == 3 && memcmp(kp, "url", 3) == 0) ||
                    (kl == 5 && memcmp(kp, "image", 5) == 0)) {
                    if (*vv == '"') {
                        const char *vend = NULL;
                        char *s = xown(jstr2(vv, e, &vend));
                        if (s && *s) found = s;
                        q = vend ? vend : skip_value(vv, e);
                        continue;
                    }
                }
                q = skip_value(vv, e);
            }
            if (found) { ptrs[n] = found; lens[n] = strlen(found); total += lens[n] + 1; n++; }
            p = q;
        } else p = skip_value(p, e);
    }
    if (!n) return NULL;
    char *out = aalloc(total + 1);
    size_t o = 0;
    for (int i = 0; i < n; i++) {
        if (i) out[o++] = '\n';
        memcpy(out + o, ptrs[i], lens[i]); o += lens[i];
    }
    out[o] = 0;
    return out;
}

static const char *parse_app(K2App *a, const char *s, const char *e) {
    memset(a, 0, sizeof(*a));
    char *dev_name = NULL, *v_version = NULL, *v_date = NULL, *v_build = NULL;
    char *v_vdesc = NULL, *v_dl = NULL, *v_size = NULL, *a_size = NULL;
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
        switch (kl) {
        case 4:
            if (memcmp(kp, "name", 4) == 0) a->name = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "size", 4) == 0) { if (*v == '"') a_size = xown(jstr2(v, e, &vend)); else a_size = "0"; }
            break;
        case 7:
            if (memcmp(kp, "version", 7) == 0) a->version = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "iconURL", 7) == 0) a->icon_url = xown(jstr2(v, e, &vend));
            break;
        case 8:
            if (memcmp(kp, "versions", 8) == 0) {
                if (*v == '[') {
                    const char *q = skip_ws(v + 1, e);
                    if (q < e && *q != ']') {
                        const char *ve = e;
                        if (*q == '{') {
                            const char *vp = q + 1;
                            for (;;) {
                                vp = skip_ws(vp, e);
                                if (vp >= e) { ve = e; break; }
                                if (*vp == '}') { ve = vp + 1; break; }
                                if (*vp == ',') { vp++; continue; }
                                const char *vkp; size_t vkl;
                                const char *vv = read_key(vp, e, &vkp, &vkl);
                                if (!vv) { ve = vp; break; }
                                const char *vvend = NULL;
                                switch (vkl) {
                                case 4:
                                    if (memcmp(vkp, "date", 4) == 0) v_date = xown(jstr2(vv, e, &vvend));
                                    else if (memcmp(vkp, "size", 4) == 0) v_size = xown(jstr2(vv, e, &vvend));
                                    break;
                                case 7:
                                    if (memcmp(vkp, "version", 7) == 0) v_version = xown(jstr2(vv, e, &vvend));
                                    break;
                                case 11:
                                    if (memcmp(vkp, "downloadURL", 11) == 0) v_dl = xown(jstr2(vv, e, &vvend));
                                    break;
                                case 12:
                                    if (memcmp(vkp, "buildVersion", 12) == 0) v_build = xown(jstr2(vv, e, &vvend));
                                    break;
                                case 20:
                                    if (memcmp(vkp, "localizedDescription", 20) == 0) v_vdesc = xown(jstr2(vv, e, &vvend));
                                    break;
                                default: break;
                                }
                                vp = vvend ? vvend : skip_value(vv, e);
                            }
                        } else {
                            ve = skip_value(q, e);
                        }
                        vend = skip_to_array_end(ve, e);
                    } else if (q < e) {
                        vend = q + 1;
                    }
                }
            }
            else if (memcmp(kp, "subtitle", 8) == 0) a->subtitle = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "category", 8) == 0) a->category = xown(jstr2(v, e, &vend));
            break;
        case 9:
            if (memcmp(kp, "developer", 9) == 0) a->developer = xown(jstr2(v, e, &vend));
            break;
        case 11:
            if (memcmp(kp, "versionDate", 11) == 0) a->date = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "downloadURL", 11) == 0) a->download_url = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "screenshots", 11) == 0) { a->screenshots = parse_screens(v, e); vend = skip_value(v, e); }
            break;
        case 14:
            if (memcmp(kp, "screenshotURLs", 14) == 0) { a->screenshots = parse_screens(v, e); vend = skip_value(v, e); }
            break;
        case 13:
            if (memcmp(kp, "developerName", 13) == 0) dev_name = xown(jstr2(v, e, &vend));
            break;
        case 16:
            if (memcmp(kp, "bundleIdentifier", 16) == 0) a->bundle_id = xown(jstr2(v, e, &vend));
            break;
        case 18:
            if (memcmp(kp, "versionDescription", 18) == 0) a->vdesc = xown(jstr2(v, e, &vend));
            break;
        case 20:
            if (memcmp(kp, "localizedDescription", 20) == 0) a->desc = xown(jstr2(v, e, &vend));
            break;
        default: break;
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
    if (!a->size && a_size) a->size = atoll(a_size);
    if (!a->version) a->version = xdup("0");
    return (p < e && *p == '}') ? p + 1 : p;
}
void k2_repo_clear(void) {
    free(apps); apps = NULL; n_apps = cap_apps = 0;
    free(arena); arena = NULL; arena_used = arena_cap = 0;
    r_name = r_id = r_sub = r_desc = r_web = r_icon = r_header = r_tint = NULL;
}

static const char *parse_apps_array(const char *p, const char *e) {
    while (p < e) {
        p = skip_ws(p, e);
        if (p >= e) break;
        if (*p == ',') { p++; continue; }
        if (*p == ']') return p + 1;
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
    return p;
}

int k2_repo_parse(const char *json, size_t n) {
    if (!json || !n) return 0;
    const char *s = json, *e = json + n;
    k2_repo_clear();
    arena_cap = n * 2 + 4096;
    arena = malloc(arena_cap);
    if (!arena) abort();
    arena_used = 0;
    const char *p = skip_ws(s, e);
    if (p >= e || *p != '{') { k2_repo_clear(); return 0; }
    p++;
    int seen_apps = 0;
    for (;;) {
        p = skip_ws(p, e);
        if (p >= e || *p == '}') break;
        if (*p == ',') { p++; continue; }
        const char *kp; size_t kl;
        const char *v = read_key(p, e, &kp, &kl);
        if (!v) break;
        const char *vend = NULL;
        switch (kl) {
        case 4:
            if (memcmp(kp, "name", 4) == 0) r_name = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "apps", 4) == 0 && *v == '[') {
                seen_apps = 1;
                p = parse_apps_array(v + 1, e);
                break;
            }
            break;
        case 7:
            if (memcmp(kp, "iconURL", 7) == 0) r_icon = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "website", 7) == 0) r_web = xown(jstr2(v, e, &vend));
            break;
        case 8:
            if (memcmp(kp, "subtitle", 8) == 0) r_sub = xown(jstr2(v, e, &vend));
            break;
        case 9:
            if (memcmp(kp, "headerURL", 9) == 0) r_header = xown(jstr2(v, e, &vend));
            else if (memcmp(kp, "tintColor", 9) == 0) r_tint = xown(jstr2(v, e, &vend));
            break;
        case 10:
            if (memcmp(kp, "identifier", 10) == 0) r_id = xown(jstr2(v, e, &vend));
            break;
        case 11:
            if (memcmp(kp, "description", 11) == 0) r_desc = xown(jstr2(v, e, &vend));
            break;
        default: break;
        }
        p = vend ? vend : skip_value(v, e);
    }
    if (!seen_apps || !n_apps) { k2_repo_clear(); return 0; }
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
    switch (strlen(key)) {
    case 4:
        if (!strcmp(key, "name")) return a->name;
        if (!strcmp(key, "size")) { static char sb[24]; snprintf(sb, sizeof sb, "%lld", a->size); return sb; }
        break;
    case 7:
        if (!strcmp(key, "iconURL")) return a->icon_url;
        if (!strcmp(key, "version")) return a->version;
        break;
    case 8:
        if (!strcmp(key, "subtitle")) return a->subtitle;
        if (!strcmp(key, "category")) return a->category;
        break;
    case 11:
        if (!strcmp(key, "versionDate")) return a->date;
        if (!strcmp(key, "downloadURL")) return a->download_url;
        if (!strcmp(key, "screenshots")) return a->screenshots;
        break;
    case 14:
        if (!strcmp(key, "screenshotURLs")) return a->screenshots;
        break;
    case 12:
        if (!strcmp(key, "buildVersion")) return a->build;
        break;
    case 13:
        if (!strcmp(key, "developerName")) return a->developer;
        break;
    case 16:
        if (!strcmp(key, "bundleIdentifier")) return a->bundle_id;
        break;
    case 18:
        if (!strcmp(key, "versionDescription")) return a->vdesc;
        break;
    case 20:
        if (!strcmp(key, "localizedDescription")) return a->desc;
        break;
    default: break;
    }
    return NULL;
}
