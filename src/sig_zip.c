#include "sig_zip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include "unzip.h"
#include "zip.h"

static int mkdirs(const char *path) {
    char tmp[4096];
    size_t n = strlen(path);
    if (n >= sizeof(tmp)) return -2;
    memcpy(tmp, path, n + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

int sig_unzip(const char *zip_path, const char *dest_dir) {
    unzFile uf = unzOpen(zip_path);
    if (!uf) return -1;
    if (mkdirs(dest_dir) != 0) { unzClose(uf); return -2; }
    int rc = 0;
    if (unzGoToFirstFile(uf) != UNZ_OK) { unzClose(uf); return -3; }
    do {
        char name[2048];
        unz_file_info fi;
        memset(&fi, 0, sizeof(fi));
        if (unzGetCurrentFileInfo(uf, &fi, name, sizeof(name), NULL, 0, NULL, 0) != UNZ_OK) { rc = -4; break; }
        if (strstr(name, "..") || name[0] == '/') continue;
        char out[4096];
        if (snprintf(out, sizeof(out), "%s/%s", dest_dir, name) >= (int)sizeof(out)) { rc = -5; break; }
        size_t len = strlen(name);
        if (len && name[len - 1] == '/') {
            if (mkdirs(out) != 0) { rc = -6; break; }
            continue;
        }
        char *slash = strrchr(out, '/');
        if (slash) { *slash = 0; if (mkdirs(out) != 0) { rc = -7; break; } *slash = '/'; }
        if (unzOpenCurrentFile(uf) != UNZ_OK) { rc = -8; break; }
        FILE *f = fopen(out, "wb");
        if (!f) { unzCloseCurrentFile(uf); rc = -9; break; }
        unsigned char buf[65536];
        int got;
        while ((got = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0) {
            if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) { rc = -10; break; }
        }
        if (got < 0) rc = -11;
        fclose(f);
        unzCloseCurrentFile(uf);
        if (rc) break;
        mode_t mode = (mode_t)((fi.external_fa >> 16) & 0xFFFF);
        if (mode) chmod(out, mode & 0777);
        else if (strstr(name, "Payload/") && strchr(name, '/')) {
            const char *rest = strstr(name, ".app/");
            if (rest && !strchr(rest + 5, '/') && !strstr(rest + 5, ".dylib")) chmod(out, 0755);
        }
    } while (unzGoToNextFile(uf) == UNZ_OK);
    unzClose(uf);
    return rc;
}

/* Reads Payload/<App>.app/Info.plist straight from the zip without extracting the IPA. */
char *sig_read_app_info(const char *zip_path, size_t *out_n) {
    if (out_n) *out_n = 0;
    unzFile uf = unzOpen(zip_path);
    if (!uf) return NULL;
    char *res = NULL;
    if (unzGoToFirstFile(uf) == UNZ_OK) {
        do {
            char name[2048];
            unz_file_info fi;
            memset(&fi, 0, sizeof(fi));
            if (unzGetCurrentFileInfo(uf, &fi, name, sizeof(name), NULL, 0, NULL, 0) != UNZ_OK) break;
            size_t n = strlen(name);
            if (n > 19 && strncmp(name, "Payload/", 8) == 0 &&
                strcmp(name + n - 11, "/Info.plist") == 0 &&
                memchr(name + 8, '/', n - 11 - 8) == NULL) {
                if (unzOpenCurrentFile(uf) != UNZ_OK) break;
                size_t sz = (size_t)fi.uncompressed_size;
                char *buf = malloc(sz + 1);
                if (!buf) { unzCloseCurrentFile(uf); break; }
                int got = unzReadCurrentFile(uf, buf, (unsigned)sz);
                unzCloseCurrentFile(uf);
                if (got >= 0) { buf[got] = 0; res = buf; if (out_n) *out_n = (size_t)got; }
                else free(buf);
                break;
            }
        } while (unzGoToNextFile(uf) == UNZ_OK);
    }
    unzClose(uf);
    return res;
}

static char *zdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *o = malloc(n);
    if (o) memcpy(o, s, n);
    return o;
}

typedef struct { char *rel; char *full; } zitem;

static int add_dir(zipFile zf, const char *base, const char *rel0, const char *full0) {
    (void)base;
    size_t cap = 16, n = 0;
    zitem *stack = malloc(cap * sizeof *stack);
    unsigned char *buf = malloc(65536);
    if (!stack || !buf) { free(stack); free(buf); return -1; }
    stack[n].rel = zdup(rel0);
    stack[n].full = zdup(full0);
    if (!stack[n].rel || !stack[n].full) {
        free(stack[0].rel); free(stack[0].full); free(stack); free(buf); return -1;
    }
    n++;
    int rc = 0;
    while (n && !rc) {
        zitem it = stack[--n];
        DIR *d = opendir(it.full);
        if (!d) { rc = -1; free(it.rel); free(it.full); break; }
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char *crel = malloc(4096), *cfull = malloc(4096);
            if (!crel || !cfull) { free(crel); free(cfull); rc = -1; break; }
            if (snprintf(crel, 4096, "%s%s%s", it.rel, it.rel[0] ? "/" : "", e->d_name) >= 4096 ||
                snprintf(cfull, 4096, "%s/%s", it.full, e->d_name) >= 4096) {
                free(crel); free(cfull); rc = -1; break;
            }
            struct stat st;
            if (lstat(cfull, &st) != 0) { free(crel); free(cfull); rc = -1; break; }
            if (S_ISDIR(st.st_mode)) {
                size_t dl = strlen(crel) + 2;
                char *dname = malloc(dl);
                if (!dname) { free(crel); free(cfull); rc = -1; break; }
                snprintf(dname, dl, "%s/", crel);
                zip_fileinfo zi; memset(&zi, 0, sizeof(zi));
                zi.external_fa = (uint32_t)(((st.st_mode & 0777) | 0040000) << 16);
                int zrc = zipOpenNewFileInZip(zf, dname, &zi, NULL, 0, NULL, 0, NULL, Z_DEFLATED, Z_DEFAULT_COMPRESSION);
                free(dname);
                if (zrc != ZIP_OK) { free(crel); free(cfull); rc = -2; break; }
                zipCloseFileInZip(zf);
                if (n == cap) {
                    size_t ncap = cap * 2;
                    zitem *ns = realloc(stack, ncap * sizeof *ns);
                    if (!ns) { free(crel); free(cfull); rc = -3; break; }
                    stack = ns; cap = ncap;
                }
                stack[n].rel = crel; stack[n].full = cfull; n++;
            } else if (S_ISREG(st.st_mode)) {
                FILE *in = fopen(cfull, "rb");
                if (!in) { free(crel); free(cfull); rc = -4; break; }
                zip_fileinfo zi; memset(&zi, 0, sizeof(zi));
                mode_t mode = (st.st_mode & 0777) ? (st.st_mode & 0777) : 0644;
                zi.external_fa = (uint32_t)((mode | 0100000) << 16);
                if (zipOpenNewFileInZip(zf, crel, &zi, NULL, 0, NULL, 0, NULL, Z_DEFLATED, Z_DEFAULT_COMPRESSION) != ZIP_OK) {
                    fclose(in); free(crel); free(cfull); rc = -5; break;
                }
                size_t got;
                while ((got = fread(buf, 1, 65536, in)) > 0) {
                    if (zipWriteInFileInZip(zf, buf, (unsigned)got) != ZIP_OK) { rc = -6; break; }
                }
                fclose(in);
                zipCloseFileInZip(zf);
                free(crel); free(cfull);
                if (rc) break;
            } else {
                free(crel); free(cfull);
            }
        }
        closedir(d);
        free(it.rel); free(it.full);
    }
    while (n) { free(stack[--n].rel); free(stack[n].full); }
    free(stack);
    free(buf);
    return rc;
}

int sig_zip_dir(const char *base_dir, const char *out_zip) {
    unlink(out_zip);
    zipFile zf = zipOpen(out_zip, APPEND_STATUS_CREATE);
    if (!zf) return -1;
    int rc = add_dir(zf, base_dir, "", base_dir);
    if (zipClose(zf, NULL) != ZIP_OK && rc == 0) rc = -2;
    return rc;
}
