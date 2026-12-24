// Local sigilo OTA server: serves the IPA over plain HTTP on 127.0.0.1.
// The HTTPS manifest (api.palera.in/genPlist) points to this loopback URL:
// iOS rejects a self-signed certificate for itms-services.
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/stat.h>

static volatile int g_stop = 0;
static volatile int g_delivered = 0;
static int g_listen = -1;
static pthread_t g_thread;
static bool g_started = false;
static char g_ipa[1024];
static char g_ipa_path[64];

static int send_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, buf, len, 0);
        if (n < 0) { if (errno == EINTR) continue; return -1; }
        if (n == 0) return -1;
        buf += n; len -= (size_t)n;
    }
    return 0;
}

// Finds a header (case-insensitive) in the raw request.
static const char *find_header_ci(const char *req, const char *name) {
    size_t n = strlen(name);
    for (const char *p = req; *p; p++) {
        if (p != req && p[-1] != '\n') continue;
        size_t i = 0;
        while (i < n && p[i]) {
            char a = p[i], b = name[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            i++;
        }
        if (i == n && p[n] == ':') return p + n + 1;
    }
    return NULL;
}

static void handle_client(int fd);
typedef struct { int fd; } ota_conn_arg;

static void *client_thread(void *arg) {
    int fd = ((ota_conn_arg *)arg)->fd;
    free(arg);
    handle_client(fd);
    return NULL;
}

static int read_request(int fd, char *req, size_t cap) {
    size_t len = 0;
    while (len + 1 < cap) {
        ssize_t n = recv(fd, req + len, cap - 1 - len, 0);
        if (n <= 0) break;
        len += (size_t)n;
        req[len] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    return (int)len;
}

extern void sig_log_ota(const char *msg);

static void handle_client(int fd) {
    char req[4096];
    int n = read_request(fd, req, sizeof(req));
    if (n <= 0) { close(fd); return; }
    char method[16] = {0}, path[512] = {0};
    sscanf(req, "%15s %511s", method, path);
    { const char *rg = find_header_ci(req, "Range"); char lb[256];
      snprintf(lb, sizeof lb, "OTA %s %s range=%.120s", method, path, rg ? rg : "-");
      sig_log_ota(lb); }
    char *q = strchr(path, '?'); if (q) *q = 0;
    if (strcmp(path, g_ipa_path) != 0) {
        const char *e = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, e, strlen(e));
        close(fd);
        return;
    }
    if (strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0) {
        const char *e = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, e, strlen(e));
        close(fd);
        return;
    }
    FILE *f = fopen(g_ipa, "rb");
    if (!f) {
        const char *e = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, e, strlen(e));
        close(fd);
        return;
    }
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || st.st_size <= 0) {
        fclose(f);
        const char *e = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, e, strlen(e));
        close(fd);
        return;
    }
    off_t total = st.st_size;
    off_t start = 0, end = total - 1;
    bool partial = false;
    const char *rh = find_header_ci(req, "Range");
    if (rh) {
        while (*rh == ' ' || *rh == '\t') rh++;
        if (strncmp(rh, "bytes=", 6) == 0) {
            const char *s = rh + 6;
            const char *dash = strchr(s, '-');
            if (dash && !strchr(s, ',')) {
                if (dash == s) {
                    long long suffix = atoll(dash + 1);
                    if (suffix > 0) {
                        start = total - suffix;
                        if (start < 0) start = 0;
                        partial = true;
                    }
                } else {
                    start = atoll(s);
                    if (dash[1] != '\0' && dash[1] != ' ' && dash[1] != '\r' && dash[1] != '\n')
                        end = atoll(dash + 1);
                    if (end >= total) end = total - 1;
                    partial = true;
                }
            }
        }
        if (partial && (start < 0 || start >= total || end < start)) {
            char e[256];
            snprintf(e, sizeof e,
                "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%lld\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                (long long)total);
            send_all(fd, e, strlen(e));
            fclose(f);
            close(fd);
            return;
        }
    }
    char hdr[512];
    if (partial) {
        snprintf(hdr, sizeof hdr,
            "HTTP/1.1 206 Partial Content\r\nContent-Type: application/octet-stream\r\n"
            "Content-Length: %lld\r\nContent-Range: bytes %lld-%lld/%lld\r\n"
            "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n",
            (long long)(end - start + 1), (long long)start, (long long)end, (long long)total);
    } else {
        snprintf(hdr, sizeof hdr,
            "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
            "Content-Length: %lld\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n",
            (long long)total);
    }
    if (send_all(fd, hdr, strlen(hdr)) == 0 && strcmp(method, "GET") == 0) {
        if (fseeko(f, start, SEEK_SET) == 0) {
            char buf[65536];
            off_t left = end - start + 1;
            while (left > 0) {
                size_t want = left < (off_t)sizeof buf ? (size_t)left : sizeof buf;
                size_t r = fread(buf, 1, want, f);
                if (r == 0) break;
                if (send_all(fd, buf, r) != 0) break;
                left -= (off_t)r;
            }
        }
    }
    fclose(f);
    { char lb[128]; snprintf(lb, sizeof lb, "OTA done %s %lld-%lld/%lld", method, (long long)start, (long long)end, (long long)total); sig_log_ota(lb); }
    if (strcmp(method, "GET") == 0 && start == 0 && end == total - 1) g_delivered = 1;
    close(fd);
}

static void *server_loop(void *arg) {
    (void)arg;
    while (!g_stop) {
        struct pollfd pfd = { .fd = g_listen, .events = POLLIN };
        int pr = poll(&pfd, 1, 200);
        if (pr <= 0) continue;
        int cfd = accept(g_listen, NULL, NULL);
        if (cfd < 0) continue;
        struct timeval tv = { .tv_sec = 15, .tv_usec = 0 };
        setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        struct timeval stv = { .tv_sec = 30, .tv_usec = 0 };
        setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof stv);
        int one2 = 1; setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one2, sizeof one2);
        ota_conn_arg *ca = malloc(sizeof *ca);
        if (!ca) { close(cfd); continue; }
        ca->fd = cfd;
        pthread_t ct;
        if (pthread_create(&ct, NULL, client_thread, ca) == 0) pthread_detach(ct);
        else { free(ca); close(cfd); }
    }
    return NULL;
}

int sig_ota_delivered(void) { return g_delivered; }

void sig_ota_stop(void) {
    if (!g_started) return;
    g_stop = 1;
    pthread_join(g_thread, NULL);
    if (g_listen >= 0) close(g_listen);
    g_listen = -1;
    g_started = false;
}

int sig_ota_start(const char *ipa_path, const char *bundle_id, const char *version, const char *title, char *url_out, size_t url_len) {
    (void)bundle_id; (void)version; (void)title;
    sig_ota_stop();
    signal(SIGPIPE, SIG_IGN);
    snprintf(g_ipa, sizeof g_ipa, "%s", ipa_path ? ipa_path : "");
    g_delivered = 0;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -3;
    int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK); sa.sin_port = 0;
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(fd, 16) != 0) {
        close(fd); return -4;
    }
    socklen_t sl = sizeof sa;
    getsockname(fd, (struct sockaddr *)&sa, &sl);
    int port = ntohs(sa.sin_port);
    g_listen = fd; g_stop = 0;
    snprintf(g_ipa_path, sizeof g_ipa_path, "/app-%d.ipa", port);
    if (pthread_create(&g_thread, NULL, server_loop, NULL) != 0) {
        close(fd); g_listen = -1; return -5;
    }
    g_started = true;
    if (url_out && url_len) snprintf(url_out, url_len, "http://127.0.0.1:%d%s", port, g_ipa_path);
    return 0;
}
