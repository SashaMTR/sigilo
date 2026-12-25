#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "k2.h"
static int fails;
static char *rd(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); }
    fseek(f, 0, 2); long s = ftell(f); fseek(f, 0, 0);
    char *b = malloc(s + 1); fread(b, 1, s, f); fclose(f); b[s] = 0; *n = s; return b;
}
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok: %s\n", msg); } while (0)
int main(void) {
    size_t n; char *b;
    const char *kdir = getenv("K2_TEST_DIR"); if (!kdir) kdir = "/tmp/opencode/k2";
    char path[512];
    snprintf(path, sizeof path, "%s/esign.txt", kdir);
    b = rd(path, &n); char *d = k2_decode_any(b, n);
    CHECK(d && strstr(d, "https://a.example/apps.json") && strstr(d, "https://b.example/apps.json"), "source[...] eSign -> URLs");
    k2_free(d); free(b);
    snprintf(path, sizeof path, "%s/kd.txt", kdir);
    b = rd(path, &n); d = k2_decode_any(b, n);
    CHECK(d && strstr(d, "https://a.example/\nhttps://b.example/\nhttps://c.example/"), "[K$]/[M$] -> lines");
    k2_free(d); free(b);
    snprintf(path, sizeof path, "%s/b64json.txt", kdir);
    b = rd(path, &n); d = k2_decode_any(b, n);
    int c = d ? k2_repo_parse(d, strlen(d)) : 0;
    CHECK(c == 6 && strcmp(k2_repo_field("name"), "AltStore") == 0, "base64 JSON -> 6 apps");
    char docs[1024]; int l = 0;
    for (int i = 0; i < c; i++) l += snprintf(docs + l, sizeof docs - l, "%s\n", k2_app_get(i, "name"));
    docs[l ? l - 1 : 0] = 0;
    int ids[8];
    CHECK(k2_search_init(docs, c) == c, "search init");
    int h = k2_search("alt store", ids, 8);
    CHECK(h >= 1 && strcmp(k2_app_get(ids[0], "name"), "AltStore") == 0, "search AND casse ignoree");
    k2_free(d); free(b);
    {
        const char *j = "{\"apps\":[{\"name\":\"A\",\"bundleIdentifier\":\"com.a\",\"screenshots\":[\"https://x/1.png\",{\"imageURL\":\"https://x/2.png\"}],\"localizedDescription\":\"Desc A\",\"size\":\"12345\"},{\"name\":\"B\",\"screenshotURLs\":[\"https://y/3.png\"]}]}";
        int c2 = k2_repo_parse(j, strlen(j));
        const char *s0 = k2_app_get(0, "screenshots");
        const char *s1 = k2_app_get(1, "screenshots");
        CHECK(c2 == 2 && s0 && strcmp(s0, "https://x/1.png\nhttps://x/2.png") == 0 &&
              s1 && strcmp(s1, "https://y/3.png") == 0 &&
              strcmp(k2_app_get(0, "localizedDescription"), "Desc A") == 0 &&
              strcmp(k2_app_get(0, "size"), "12345") == 0, "screenshots/desc/size fields");
    }
    printf(fails ? "%d FAILURE(S)\n" : "ALL OK\n", fails);
    return fails != 0;
}
