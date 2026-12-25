#include "sig_zip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <zlib.h>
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

static void report(sig_progress_fn fn, void *ctx, double f) {
    if (!fn) return;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    fn(ctx, f);
}

int sig_unzip_progress(const char *zip_path, const char *dest_dir, sig_progress_fn fn, void *ctx) {
    unzFile uf = unzOpen(zip_path);
    if (!uf) return -1;
    if (mkdirs(dest_dir) != 0) { unzClose(uf); return -2; }
    int rc = 0;
    if (unzGoToFirstFile(uf) != UNZ_OK) { unzClose(uf); return -3; }
    uint64_t total = 0;
    do {
        unz_file_info fi;
        memset(&fi, 0, sizeof(fi));
        if (unzGetCurrentFileInfo(uf, &fi, NULL, 0, NULL, 0, NULL, 0) != UNZ_OK) break;
        total += (uint64_t)fi.uncompressed_size;
    } while (unzGoToNextFile(uf) == UNZ_OK);
    if (unzGoToFirstFile(uf) != UNZ_OK) { unzClose(uf); return -3; }
    uint64_t done = 0;
    report(fn, ctx, 0);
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
            done += (uint64_t)got;
            if (total) report(fn, ctx, (double)done / (double)total);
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
    if (!rc) report(fn, ctx, 1);
    return rc;
}

int sig_unzip(const char *zip_path, const char *dest_dir) {
    return sig_unzip_progress(zip_path, dest_dir, NULL, NULL);
}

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

typedef struct {
    char *rel;
    char *full;
    int is_dir;
    uint32_t ext_fa;
    uint16_t dos_time;
    uint16_t dos_date;
    uint64_t usize;
    size_t task_start;
    size_t task_count;
    uint32_t crc;
} zentry;

typedef struct {
    size_t entry_idx;
    uint64_t off;
    uint64_t len;
    int last;
    unsigned char *out;
    size_t out_n;
    uint32_t crc;
    int done;
    int err;
} ztask;

typedef struct {
    zentry *items;
    size_t n, cap;
    ztask *tasks;
    size_t ntasks, tcap;
    int rc;
} zlist;

static int zlist_push(zlist *z, zentry e) {
    if (z->n == z->cap) {
        size_t nc = z->cap ? z->cap * 2 : 64;
        zentry *ni = realloc(z->items, nc * sizeof *ni);
        if (!ni) return -1;
        z->items = ni; z->cap = nc;
    }
    z->items[z->n++] = e;
    return 0;
}

static int ztask_push(zlist *z, ztask t) {
    if (z->ntasks == z->tcap) {
        size_t nc = z->tcap ? z->tcap * 2 : 64;
        ztask *ni = realloc(z->tasks, nc * sizeof *ni);
        if (!ni) return -1;
        z->tasks = ni; z->tcap = nc;
    }
    z->tasks[z->ntasks++] = t;
    return 0;
}

static void dos_time_from(time_t t, uint16_t *dtime, uint16_t *ddate) {
    struct tm tmv;
    if (!localtime_r(&t, &tmv)) { *dtime = 0; *ddate = (uint16_t)((1 << 5) | 1); return; }
    int year = tmv.tm_year + 1900;
    if (year < 1980) year = 1980;
    *dtime = (uint16_t)((tmv.tm_hour << 11) | (tmv.tm_min << 5) | (tmv.tm_sec / 2));
    *ddate = (uint16_t)(((year - 1980) << 9) | ((tmv.tm_mon + 1) << 5) | tmv.tm_mday);
}

static int collect_entries(zlist *z, const char *base_dir) {
    (void)base_dir;
    char **stack_rel = NULL, **stack_full = NULL;
    size_t scap = 1, sn = 0;
    z->rc = 0;
    stack_rel = calloc(1, sizeof *stack_rel);
    stack_full = calloc(1, sizeof *stack_full);
    if (!stack_rel || !stack_full) { free(stack_rel); free(stack_full); return -1; }
    stack_rel[0] = zdup("");
    stack_full[0] = zdup(base_dir);
    if (!stack_rel[0] || !stack_full[0]) { free(stack_rel[0]); free(stack_full[0]); free(stack_rel); free(stack_full); return -1; }
    sn = 1;
    while (sn && !z->rc) {
        char *rel = stack_rel[--sn], *full = stack_full[sn];
        DIR *d = opendir(full);
        if (!d) { z->rc = -1; free(rel); free(full); break; }
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char *crel = malloc(4096), *cfull = malloc(4096);
            if (!crel || !cfull) { free(crel); free(cfull); z->rc = -1; break; }
            if (snprintf(crel, 4096, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name) >= 4096 ||
                snprintf(cfull, 4096, "%s/%s", full, e->d_name) >= 4096) {
                free(crel); free(cfull); z->rc = -1; break;
            }
            struct stat st;
            if (lstat(cfull, &st) != 0) { free(crel); free(cfull); z->rc = -1; break; }
            if (S_ISDIR(st.st_mode)) {
                size_t dl = strlen(crel) + 2;
                char *dname = malloc(dl);
                if (!dname) { free(crel); free(cfull); z->rc = -1; break; }
                snprintf(dname, dl, "%s/", crel);
                zentry ze;
                memset(&ze, 0, sizeof ze);
                ze.rel = dname;
                ze.full = NULL;
                ze.is_dir = 1;
                ze.ext_fa = (uint32_t)(((st.st_mode & 0777) | 0040000) << 16);
                dos_time_from(st.st_mtime, &ze.dos_time, &ze.dos_date);
                if (zlist_push(z, ze) != 0) { free(dname); free(crel); free(cfull); z->rc = -1; break; }
                if (sn == scap) {
                    size_t ncap = scap * 2;
                    char **nr = realloc(stack_rel, ncap * sizeof *nr);
                    if (!nr) { free(crel); free(cfull); z->rc = -1; break; }
                    stack_rel = nr;
                    char **nf = realloc(stack_full, ncap * sizeof *nf);
                    if (!nf) { free(crel); free(cfull); z->rc = -1; break; }
                    stack_full = nf;
                    scap = ncap;
                }
                stack_rel[sn] = crel;
                stack_full[sn] = cfull;
                sn++;
            } else if (S_ISREG(st.st_mode)) {
                zentry ze;
                memset(&ze, 0, sizeof ze);
                ze.rel = crel;
                ze.full = cfull;
                ze.is_dir = 0;
                mode_t mode = (st.st_mode & 0777) ? (st.st_mode & 0777) : 0644;
                ze.ext_fa = (uint32_t)((mode | 0100000) << 16);
                ze.usize = (uint64_t)st.st_size;
                dos_time_from(st.st_mtime, &ze.dos_time, &ze.dos_date);
                if (zlist_push(z, ze) != 0) { free(crel); free(cfull); z->rc = -1; break; }
            } else {
                free(crel); free(cfull);
            }
        }
        closedir(d);
        free(rel); free(full);
    }
    while (sn) { free(stack_rel[--sn]); free(stack_full[sn]); }
    free(stack_rel); free(stack_full);
    return z->rc;
}

#define ZCHUNK (4ULL * 1024ULL * 1024ULL)

typedef struct {
    zlist *z;
    size_t next_task;
    uint64_t total_bytes;
    uint64_t done_bytes;
    int err;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    sig_progress_fn fn;
    void *ctx;
    double last_report;
} zjob;

static int deflate_chunk(zjob *job, ztask *t, const char *path, unsigned char *buf) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -4;
    z_stream s;
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, Z_BEST_SPEED, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        close(fd);
        return -5;
    }
    size_t cap = 65536, used = 0;
    unsigned char *out = malloc(cap);
    if (!out) { deflateEnd(&s); close(fd); return -6; }
    uint32_t crc = (uint32_t)crc32(0L, Z_NULL, 0);
    uint64_t left = t->len, off = t->off;
    int rc = 0;
    while (left > 0) {
        size_t want = left > 131072 ? 131072 : (size_t)left;
        ssize_t got = pread(fd, buf, want, (off_t)off);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { rc = -8; break; }
        crc = (uint32_t)crc32(crc, buf, (uInt)got);
        off += (uint64_t)got;
        left -= (uint64_t)got;
        s.next_in = buf;
        s.avail_in = (uInt)got;
        do {
            if (cap - used < 65536) {
                size_t nc = cap * 2;
                unsigned char *no = realloc(out, nc);
                if (!no) { rc = -6; break; }
                out = no; cap = nc;
            }
            s.next_out = out + used;
            s.avail_out = (uInt)(cap - used);
            int zr = deflate(&s, t->last && left == 0 ? Z_FINISH : Z_NO_FLUSH);
            used = cap - s.avail_out;
            if (zr != Z_OK && zr != Z_BUF_ERROR && zr != Z_STREAM_END) { rc = -7; break; }
            if (zr == Z_STREAM_END) break;
        } while (s.avail_out == 0);
        if (rc) break;
        pthread_mutex_lock(&job->mu);
        job->done_bytes += (uint64_t)got;
        double frac = job->total_bytes ? (double)job->done_bytes / (double)job->total_bytes : 1.0;
        int emit = frac - job->last_report >= 0.005 || frac >= 1.0;
        if (emit) job->last_report = frac;
        pthread_mutex_unlock(&job->mu);
        if (emit) report(job->fn, job->ctx, frac);
    }
    if (!rc) {
        if (!t->last) {
            for (;;) {
                if (cap - used < 65536) {
                    size_t nc = cap * 2;
                    unsigned char *no = realloc(out, nc);
                    if (!no) { rc = -6; break; }
                    out = no; cap = nc;
                }
                s.next_in = Z_NULL;
                s.avail_in = 0;
                s.next_out = out + used;
                s.avail_out = (uInt)(cap - used);
                int zr = deflate(&s, Z_SYNC_FLUSH);
                used = cap - s.avail_out;
                if (zr != Z_OK) { rc = -7; break; }
                if (s.avail_out != 0) break;
            }
        } else if (s.avail_in != 0) {
            rc = -7;
        }
    }
    deflateEnd(&s);
    close(fd);
    if (rc) { free(out); return rc; }
    t->out = out;
    t->out_n = used;
    t->crc = crc;
    return 0;
}

static void *zip_worker(void *arg) {
    zjob *job = (zjob *)arg;
    unsigned char *buf = malloc(131072);
    if (!buf) {
        pthread_mutex_lock(&job->mu);
        job->err = 1;
        pthread_cond_broadcast(&job->cv);
        pthread_mutex_unlock(&job->mu);
        return NULL;
    }
    for (;;) {
        pthread_mutex_lock(&job->mu);
        if (job->err || job->next_task >= job->z->ntasks) { pthread_mutex_unlock(&job->mu); break; }
        size_t idx = job->next_task++;
        pthread_mutex_unlock(&job->mu);
        ztask *t = &job->z->tasks[idx];
        zentry *e = &job->z->items[t->entry_idx];
        int rc = deflate_chunk(job, t, e->full, buf);
        pthread_mutex_lock(&job->mu);
        t->err = rc;
        t->done = 1;
        if (rc) job->err = 1;
        pthread_cond_broadcast(&job->cv);
        pthread_mutex_unlock(&job->mu);
        if (rc) break;
    }
    free(buf);
    return NULL;
}

static int put16(FILE *f, uint16_t v) {
    unsigned char b[2] = { (unsigned char)(v & 0xFF), (unsigned char)(v >> 8) };
    return fwrite(b, 1, 2, f) == 2 ? 0 : -1;
}
static int put32(FILE *f, uint32_t v) {
    unsigned char b[4] = { (unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF), (unsigned char)((v >> 16) & 0xFF), (unsigned char)(v >> 24) };
    return fwrite(b, 1, 4, f) == 4 ? 0 : -1;
}

typedef struct { uint32_t crc, csize, usize, offset; uint16_t method, time, date; uint32_t ext_fa; const char *name; } zcentral;

static void free_zlist(zlist *z) {
    for (size_t i = 0; i < z->n; i++) { free(z->items[i].rel); free(z->items[i].full); }
    free(z->items);
    for (size_t i = 0; i < z->ntasks; i++) free(z->tasks[i].out);
    free(z->tasks);
    memset(z, 0, sizeof *z);
}

int sig_zip_dir_progress(const char *base_dir, const char *out_zip, sig_progress_fn fn, void *ctx) {
    zlist z;
    memset(&z, 0, sizeof z);
    if (collect_entries(&z, base_dir) != 0 || z.n == 0 || z.n > 65535) {
        free_zlist(&z);
        return -1;
    }
    uint64_t total_bytes = 0;
    for (size_t i = 0; i < z.n; i++) {
        zentry *e = &z.items[i];
        if (e->is_dir) continue;
        if (e->usize >= 0xFFFFFFFFULL) { free_zlist(&z); return -2; }
        e->task_start = z.ntasks;
        uint64_t off = 0;
        if (e->usize == 0) {
            ztask t;
            memset(&t, 0, sizeof t);
            t.entry_idx = i; t.off = 0; t.len = 0; t.last = 1;
            if (ztask_push(&z, t) != 0) { free_zlist(&z); return -1; }
        } else {
            while (off < e->usize) {
                uint64_t len = e->usize - off;
                if (len > ZCHUNK) len = ZCHUNK;
                ztask t;
                memset(&t, 0, sizeof t);
                t.entry_idx = i; t.off = off; t.len = len; t.last = (off + len >= e->usize);
                if (ztask_push(&z, t) != 0) { free_zlist(&z); return -1; }
                off += len;
            }
        }
        e->task_count = z.ntasks - e->task_start;
        total_bytes += e->usize;
    }
    zjob job;
    memset(&job, 0, sizeof job);
    job.z = &z;
    job.total_bytes = total_bytes;
    job.fn = fn;
    job.ctx = ctx;
    job.last_report = -1;
    pthread_mutex_init(&job.mu, NULL);
    pthread_cond_init(&job.cv, NULL);

    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    int nthreads = 2;
    if (ncpu > 8) ncpu = 8;
    if (ncpu < 2) nthreads = 1; else nthreads = (int)(ncpu > 4 ? 4 : ncpu);
    if (total_bytes < 512 * 1024 || z.ntasks < 2) nthreads = 1;
    if ((size_t)nthreads > z.ntasks) nthreads = (int)z.ntasks;

    report(fn, ctx, 0);
    unlink(out_zip);
    FILE *out = fopen(out_zip, "wb");
    if (!out) {
        pthread_mutex_destroy(&job.mu);
        pthread_cond_destroy(&job.cv);
        free_zlist(&z);
        return -1;
    }
    pthread_t *threads = calloc((size_t)nthreads, sizeof *threads);
    int started = 0;
    if (threads) {
        for (int i = 0; i < nthreads; i++) {
            if (pthread_create(&threads[i], NULL, zip_worker, &job) == 0) started++;
            else break;
        }
    }
    int rc = started > 0 ? 0 : -1;
    zcentral *cd = calloc(z.n, sizeof *cd);
    size_t cdn = 0;
    if (!cd) rc = -1;
    uint32_t offset = 0;
    if (!rc) {
        for (size_t i = 0; i < z.n && !rc; i++) {
            zentry *e = &z.items[i];
            if (e->is_dir) {
                size_t nl = strlen(e->rel);
                if (put32(out, 0x04034b50) || put16(out, 20) || put16(out, 0) || put16(out, 0) ||
                    put16(out, e->dos_time) || put16(out, e->dos_date) || put32(out, 0) || put32(out, 0) || put32(out, 0) ||
                    put16(out, (uint16_t)nl) || put16(out, 0) || fwrite(e->rel, 1, nl, out) != nl) { rc = -2; break; }
                zcentral *c = &cd[cdn++];
                memset(c, 0, sizeof *c);
                c->offset = offset;
                c->time = e->dos_time; c->date = e->dos_date;
                c->ext_fa = e->ext_fa; c->name = e->rel;
                offset += 30 + (uint32_t)nl;
            } else {
                pthread_mutex_lock(&job.mu);
                int all_done = 0;
                for (;;) {
                    if (job.err) break;
                    all_done = 1;
                    for (size_t k = 0; k < e->task_count; k++) {
                        if (!z.tasks[e->task_start + k].done) { all_done = 0; break; }
                    }
                    if (all_done) break;
                    pthread_cond_wait(&job.cv, &job.mu);
                }
                int failed = job.err;
                pthread_mutex_unlock(&job.mu);
                if (failed) { rc = -3; break; }
                uint64_t cs64 = 0;
                uint32_t crc = 0;
                for (size_t k = 0; k < e->task_count; k++) {
                    ztask *t = &z.tasks[e->task_start + k];
                    if (t->err) { rc = -3; break; }
                    cs64 += (uint64_t)t->out_n;
                    crc = (uint32_t)crc32_combine((uLong)crc, (uLong)t->crc, (z_off_t)t->len);
                }
                if (rc) break;
                if (cs64 > 0xFFFFFFFFULL) { rc = -2; break; }
                uint32_t cs = (uint32_t)cs64, us = (uint32_t)e->usize;
                e->crc = crc;
                size_t nl = strlen(e->rel);
                if (put32(out, 0x04034b50) || put16(out, 20) || put16(out, 0) || put16(out, 8) ||
                    put16(out, e->dos_time) || put16(out, e->dos_date) || put32(out, crc) ||
                    put32(out, cs) || put32(out, us) || put16(out, (uint16_t)nl) || put16(out, 0) ||
                    fwrite(e->rel, 1, nl, out) != nl) { rc = -2; break; }
                for (size_t k = 0; k < e->task_count; k++) {
                    ztask *t = &z.tasks[e->task_start + k];
                    if (t->out_n && fwrite(t->out, 1, t->out_n, out) != t->out_n) { rc = -2; break; }
                }
                if (rc) break;
                zcentral *c = &cd[cdn++];
                memset(c, 0, sizeof *c);
                c->crc = crc; c->csize = cs; c->usize = us; c->method = 8;
                c->time = e->dos_time; c->date = e->dos_date; c->offset = offset;
                c->ext_fa = e->ext_fa; c->name = e->rel;
                offset += 30 + (uint32_t)nl + cs;
                for (size_t k = 0; k < e->task_count; k++) { free(z.tasks[e->task_start + k].out); z.tasks[e->task_start + k].out = NULL; }
            }
        }
        uint32_t cd_off = offset, cd_size = 0;
        if (!rc) {
            for (size_t i = 0; i < cdn; i++) {
                zcentral *c = &cd[i];
                size_t nl = strlen(c->name);
                if (put32(out, 0x02014b50) || put16(out, 0x031E) || put16(out, 20) || put16(out, 0) ||
                    put16(out, c->method) || put16(out, c->time) || put16(out, c->date) ||
                    put32(out, c->crc) || put32(out, c->csize) || put32(out, c->usize) ||
                    put16(out, (uint16_t)nl) || put16(out, 0) || put16(out, 0) || put16(out, 0) || put16(out, 0) ||
                    put32(out, c->ext_fa) || put32(out, c->offset) ||
                    fwrite(c->name, 1, nl, out) != nl) { rc = -2; break; }
                cd_size += 46 + (uint32_t)nl;
            }
        }
        if (!rc) {
            if (put32(out, 0x06054b50) || put16(out, 0) || put16(out, 0) ||
                put16(out, (uint16_t)cdn) || put16(out, (uint16_t)cdn) ||
                put32(out, cd_size) || put32(out, cd_off) || put16(out, 0)) rc = -2;
        }
        if (fflush(out) != 0 || ferror(out)) rc = -2;
    }
    pthread_mutex_lock(&job.mu);
    job.err = 1;
    pthread_cond_broadcast(&job.cv);
    pthread_mutex_unlock(&job.mu);
    for (int i = 0; i < started; i++) pthread_join(threads[i], NULL);
    free(threads); free(cd);
    if (fclose(out) != 0 && !rc) rc = -2;
    if (rc) unlink(out_zip);
    else report(fn, ctx, 1);
    free_zlist(&z);
    pthread_mutex_destroy(&job.mu);
    pthread_cond_destroy(&job.cv);
    return rc;
}

int sig_zip_dir(const char *base_dir, const char *out_zip) {
    return sig_zip_dir_progress(base_dir, out_zip, NULL, NULL);
}
