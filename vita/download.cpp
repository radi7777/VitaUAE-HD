#include "lang.h"
#include "download.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>

// The Vita's own list of certificate authorities is too old for many sites.
asm(".section .rodata\n.global ca_list\n.global ca_list_end\nca_list:\n.incbin \"" CA_FILE "\"\nca_list_end:\n.byte 0\n.balign 4\n.text");
extern "C" const char ca_list[], ca_list_end[];

extern bool vita_net_start();  // bsdsocket_vita.cpp

static int64_t now_ms() { return sceKernelGetProcessTimeWide() / 1000; }

extern "C" {
mbedtls_ms_time_t mbedtls_ms_time(void) { return now_ms(); }

int mbedtls_hardware_poll(void *, unsigned char *out, size_t size, size_t *written) {
    *written = 0;
    while (size) {
        const size_t n = size < 32 ? size : 32;
        if (sceKernelGetRandomNumber(out, n) < 0) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
        out += n;
        size -= n;
        *written += n;
    }
    return 0;
}
}
#else  // tools/test_download.cpp
extern const char *ca_list, *ca_list_end;
static bool vita_net_start() { return true; }
static int64_t now_ms() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000ll + t.tv_nsec / 1000000;
}
#endif

enum { CONNECT_MS = 20000, SILENCE_MS = 30000, REDIRECTS = 5, MAX_HEADER = 32768 };

enum Result { OK, ABORTED, NO_SERVER, NOT_TRUSTED, HTTP_STATUS, NOT_WRITTEN, BROKEN };

struct Loader {
    bool (*progress)(double done, double size);
    FILE *file;
    int status = 0;        // of HTTP
    int tls_error = 0;     // for the log
    std::string redirect;

    mbedtls_x509_crt authorities;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;

    double done = 0, size = 0;
    int64_t shown = 0, heard = 0;
    int sock = -1;
    bool ready = false;  // the socket, after wait()

    Loader() {
        mbedtls_x509_crt_init(&authorities);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
    }
    ~Loader() {
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
        mbedtls_x509_crt_free(&authorities);
    }

    bool prepare() {
        // Without a list nothing is trusted. A single unreadable one does no harm.
        mbedtls_x509_crt_parse(&authorities, (const unsigned char *)ca_list, ca_list_end - ca_list + 1);
        tls_error = mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, NULL, 0);
        return authorities.version && !tls_error;
    }

    // Shows how far it is. False if the user cancelled.
    bool go_on() {
        const int64_t now = now_ms();
        if (now - shown < 30) return true;
        shown = now;
        return progress(done, size);
    }

    // Waits for the socket for a moment. `limit` is how long nothing may happen.
    Result wait(bool to_write, int limit) {
        if (!go_on()) return ABORTED;
        if (now_ms() - heard > limit) return NO_SERVER;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(sock, &set);
        struct timeval t = { 0, 50000 };
        const int n = select(sock + 1, to_write ? NULL : &set, to_write ? &set : NULL, NULL, &t);
        ready = n > 0;
        return n < 0 && errno != EINTR ? BROKEN : OK;
    }

    static int send_some(void *self, const unsigned char *data, size_t n) {
        const int r = send(((Loader *)self)->sock, data, n, 0);
        if (r >= 0) return r;
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    }
    static int receive_some(void *self, unsigned char *data, size_t n) {
        Loader *const l = (Loader *)self;
        const int r = recv(l->sock, data, n, 0);
        if (r > 0) l->heard = now_ms();
        if (r >= 0) return r;
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    }

    Result connect_to(const std::string &host, const std::string &port) {
        struct addrinfo want, *list = NULL;
        memset(&want, 0, sizeof want);
        want.ai_family = AF_INET;
        want.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), port.c_str(), &want, &list) || !list) return NO_SERVER;
        Result r = NO_SERVER;
        for (struct addrinfo *a = list; a && r == NO_SERVER; a = a->ai_next) {
            if (sock >= 0) close(sock);
            sock = socket(a->ai_family, a->ai_socktype, 0);
            if (sock < 0) continue;
            fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
            heard = now_ms();
            if (!connect(sock, a->ai_addr, a->ai_addrlen)) r = OK;
            else if (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN)
                for (;;) {
                    r = wait(true, CONNECT_MS);
                    if (r != OK) break;
                    if (!ready) continue;
                    int error = 0;
                    socklen_t n = sizeof error;
                    if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &n) || error) r = NO_SERVER;
                    break;
                }
        }
        freeaddrinfo(list);
        return r;
    }

    Result failed(int error) {
        tls_error = error;
        return error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED ? NOT_TRUSTED : BROKEN;
    }

    // Reads on until something is there. 0 bytes: the server ended properly.
    Result read(mbedtls_ssl_context &ssl, std::string &out) {
        static unsigned char buffer[16384];
        for (;;) {
            const int n = mbedtls_ssl_read(&ssl, buffer, sizeof buffer);
            if (n > 0) {
                out.append((const char *)buffer, n);
                return go_on() ? OK : ABORTED;
            }
            if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return OK;
            if (n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE) return failed(n ? n : MBEDTLS_ERR_SSL_CONN_EOF);
            const Result r = wait(n == MBEDTLS_ERR_SSL_WANT_WRITE, SILENCE_MS);
            if (r != OK) return r;
        }
    }

    bool write(const char *data, size_t n) {
        done += n;
        return fwrite(data, 1, n, file) == n;
    }

    Result answer(mbedtls_ssl_context &ssl) {
        std::string in;
        size_t end;
        while ((end = in.find("\r\n\r\n")) == std::string::npos) {
            const size_t before = in.size();
            const Result r = read(ssl, in);
            if (r != OK) return r;
            if (in.size() == before || in.size() > MAX_HEADER) return BROKEN;
        }
        if (sscanf(in.c_str(), "HTTP/%*d.%*d %d", &status) != 1) return BROKEN;
        bool chunked = false, sized = false;
        unsigned long long length = 0;
        for (size_t at = in.find("\r\n") + 2; at < end;) {
            const size_t stop = in.find("\r\n", at), colon = in.find(':', at);
            if (colon < stop) {
                const std::string name = in.substr(at, colon - at);
                const size_t from = in.find_first_not_of(" \t", colon + 1);
                const std::string value = from < stop ? in.substr(from, stop - from) : "";
                if (!strcasecmp(name.c_str(), "Location")) redirect = value;
                if (!strcasecmp(name.c_str(), "Transfer-Encoding")) chunked = strcasestr(value.c_str(), "chunked") != NULL;
                if (!strcasecmp(name.c_str(), "Content-Length")) {
                    char *rest;
                    length = strtoull(value.c_str(), &rest, 10);
                    sized = rest != value.c_str();
                }
            }
            at = stop + 2;
        }
        if (status >= 300 && status < 400 && !redirect.empty()) return OK;
        redirect.clear();
        if (status != 200) return HTTP_STATUS;
        in.erase(0, end + 4);
        size = sized && !chunked ? (double)length : 0;

        if (!chunked) {
            for (;;) {
                if (sized && in.size() > length) in.resize(length);
                if (!write(in.data(), in.size())) return NOT_WRITTEN;
                length -= in.size();
                if (sized && !length) return OK;
                in.clear();
                const Result r = read(ssl, in);
                if (r != OK) return r;
                if (in.empty()) return sized ? BROKEN : OK;  // too short, or the end
            }
        }
        for (;;) {
            size_t line;
            while ((line = in.find("\r\n")) == std::string::npos) {
                const size_t before = in.size();
                const Result r = read(ssl, in);
                if (r != OK) return r;
                if (in.size() == before || before > MAX_HEADER) return BROKEN;
            }
            char *rest;
            const unsigned long long part = strtoull(in.c_str(), &rest, 16);
            if (rest == in.c_str() || part > 0x7fffffff) return BROKEN;
            if (!part) return OK;
            in.erase(0, line + 2);
            for (unsigned long long left = part + 2; left;) {  // with the line end behind it
                if (in.empty()) {
                    const Result r = read(ssl, in);
                    if (r != OK) return r;
                    if (in.empty()) return BROKEN;
                }
                const size_t n = in.size() < left ? in.size() : (size_t)left;
                const size_t data = left > 2 ? (n < left - 2 ? n : (size_t)(left - 2)) : 0;
                if (data && !write(in.data(), data)) return NOT_WRITTEN;
                in.erase(0, n);
                left -= n;
            }
        }
    }

    Result talk(mbedtls_ssl_context &ssl, mbedtls_ssl_config &config, const std::string &host, const std::string &path) {
        int r = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        if (r) return failed(r);
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config, &authorities, NULL);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
        if ((r = mbedtls_ssl_setup(&ssl, &config)) || (r = mbedtls_ssl_set_hostname(&ssl, host.c_str()))) return failed(r);
        mbedtls_ssl_set_bio(&ssl, this, send_some, receive_some, NULL);
        while ((r = mbedtls_ssl_handshake(&ssl))) {
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) return failed(r);
            const Result w = wait(r == MBEDTLS_ERR_SSL_WANT_WRITE, SILENCE_MS);
            if (w != OK) return w;
        }
        const std::string ask = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUser-Agent: VitaUAE-HD\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        for (size_t sent = 0; sent < ask.size();) {
            r = mbedtls_ssl_write(&ssl, (const unsigned char *)ask.data() + sent, ask.size() - sent);
            if (r > 0) sent += r;
            else if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) return failed(r);
            else {
                const Result w = wait(r == MBEDTLS_ERR_SSL_WANT_WRITE, SILENCE_MS);
                if (w != OK) return w;
            }
        }
        return answer(ssl);
    }

    Result get(std::string url) {
        for (int i = 0; i <= REDIRECTS; i++) {
            if (strncasecmp(url.c_str(), "https://", 8)) return BROKEN;  // never without encryption
            size_t slash = url.find_first_of("/?#", 8);
            if (slash == std::string::npos) slash = url.size();
            std::string host = url.substr(8, slash - 8), port = "443", path = url.substr(slash, url.find('#', slash) - slash);
            if (path.empty() || path[0] != '/') path = "/" + path;
            const size_t colon = host.find(':');
            if (colon != std::string::npos) {
                port = host.substr(colon + 1);
                host.resize(colon);
            }
            for (const char c : host + path)
                if ((unsigned char)c <= ' ') return BROKEN;

            redirect.clear();
            Result r = connect_to(host, port);
            if (r == OK) {
                mbedtls_ssl_context ssl;
                mbedtls_ssl_config config;
                mbedtls_ssl_init(&ssl);
                mbedtls_ssl_config_init(&config);
                r = talk(ssl, config, host, path);
                if (r == OK) mbedtls_ssl_close_notify(&ssl);
                mbedtls_ssl_free(&ssl);
                mbedtls_ssl_config_free(&config);
            }
            if (sock >= 0) close(sock);
            sock = -1;
            if (r != OK || redirect.empty()) return r;
            if (redirect.compare(0, 2, "//") == 0) url = "https:" + redirect;
            else if (redirect[0] == '/') url = url.substr(0, slash) + redirect;
            else url = redirect;
        }
        return BROKEN;
    }
};

std::string download(const std::string &url, const std::string &file, bool (*progress)(double done, double size)) {
    if (!vita_net_start()) return tr("Das Netzwerk der Vita ist nicht erreichbar.");
    FILE *f = fopen(file.c_str(), "wb");
    if (!f) return tr("Die Datei konnte nicht angelegt werden. Ist die Speicherkarte voll?");
    Loader *const l = new Loader();
    l->progress = progress;
    l->file = f;
    Result r = l->prepare() ? l->get(url) : BROKEN;
    const int status = l->status, tls_error = l->tls_error;
    delete l;
    if (fclose(f) && r == OK) r = NOT_WRITTEN;
    printf("download: %s: result %d, TLS -0x%04x, HTTP %d\n", url.c_str(), r, -tls_error, status);
    if (r == OK) return "";
    remove(file.c_str());
    switch (r) {
    case ABORTED: return tr("Abgebrochen.");
    case NO_SERVER: return tr("Der Server ist nicht erreichbar. Ist das WLAN an?");
    case NOT_TRUSTED: return tr("Die Verbindung ist nicht vertrauenswürdig. Stimmen Datum und Uhrzeit der Vita?");
    case HTTP_STATUS: return tr("Die Datei gibt es auf dem Server nicht mehr (Fehler ") + std::to_string(status) + ").";
    case NOT_WRITTEN: return tr("Die Datei konnte nicht geschrieben werden. Ist die Speicherkarte voll?");
    default: {
        char code[32];
        snprintf(code, sizeof code, "TLS -0x%04x, HTTP %d", -tls_error, status);
        return std::string(tr("Fehler beim Laden: ")) + code;
    }
    }
}
