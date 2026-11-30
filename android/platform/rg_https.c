/* rg_https.c -- rg_platform_http for packages/common/rg_account.h on Android (RG_ACCOUNT_PLATFORM_HTTP): the desktop shells
 * out to curl, Android has no curl, so the IDUNA account calls (guest-register / guest-login / self-ticket) go through mbedTLS
 * here instead. Same TLS setup as the crash reporter (launcher/report.c): the system CA store, verification required (fail
 * closed), TLS 1.2. One request per connection (Connection: close); chunked replies are decoded. Portable C: builds on the
 * desktop too, so tests can drive it against a real server. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psa/crypto.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>

static const char *const RG_CA_PATHS[] = {"/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts",
                                          "/etc/ssl/certs/ca-certificates.crt", NULL};

static int tls_write_all(mbedtls_ssl_context *ssl, const char *p, size_t len) {
    while (len) {
        int r = mbedtls_ssl_write(ssl, (const unsigned char *)p, len);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) return -1;
        p += r; len -= (size_t)r;
    }
    return 0;
}

/* In-place decode of a chunked body; returns its new length. */
static size_t dechunk(char *b, size_t n) {
    size_t in = 0, out = 0;
    while (in < n) {
        char *end;
        unsigned long sz = strtoul(b + in, &end, 16);
        char *crlf = strstr(b + in, "\r\n");
        if (!crlf || end == b + in) break;
        in = (size_t)(crlf - b) + 2;
        if (sz == 0 || in + sz > n) break;
        memmove(b + out, b + in, sz);
        out += sz; in += sz + 2;
    }
    b[out] = 0;
    return out;
}

int rg_platform_http(const char *base_url, const char *method, const char *path, const char *bearer,
                     const char *body, char *resp, size_t resp_n, int *status) {
    *status = 0;
    if (resp_n) resp[0] = 0;
    if (strncmp(base_url, "https://", 8) != 0) return -1; /* the account flow only ever talks to IDUNA over TLS */
    char host[160], port[8] = "443";
    snprintf(host, sizeof host, "%s", base_url + 8);
    char *slash = strchr(host, '/'); if (slash) *slash = 0;
    char *colon = strchr(host, ':');
    if (colon) { *colon = 0; snprintf(port, sizeof port, "%s", colon + 1); }

    int rc = -1;
    mbedtls_net_context net; mbedtls_ssl_context ssl; mbedtls_ssl_config conf;
    mbedtls_x509_crt ca; mbedtls_entropy_context ent; mbedtls_ctr_drbg_context drbg;
    mbedtls_net_init(&net); mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca); mbedtls_entropy_init(&ent); mbedtls_ctr_drbg_init(&drbg);
    char *buf = NULL;
    const size_t cap = 16384;

    if (psa_crypto_init() != PSA_SUCCESS) goto out;
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, (const unsigned char *)"rg", 2) != 0) goto out;
    int loaded = 0;
    for (int i = 0; RG_CA_PATHS[i]; i++)
        if (mbedtls_x509_crt_parse_path(&ca, RG_CA_PATHS[i]) >= 0 || mbedtls_x509_crt_parse_file(&ca, RG_CA_PATHS[i]) == 0) loaded = 1;
    if (!loaded || ca.version == 0) goto out; /* fail closed: never send a credential without verifying the server */

    char req[2600];
    size_t blen = body ? strlen(body) : 0;
    int hl = snprintf(req, sizeof req, "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: redgarden-android/1\r\nAccept: application/json\r\n"
                      "Connection: close\r\n", method, path, host);
    if (bearer && *bearer) hl += snprintf(req + hl, sizeof req - (size_t)hl, "Authorization: Bearer %s\r\n", bearer);
    if (body) hl += snprintf(req + hl, sizeof req - (size_t)hl, "Content-Type: application/json\r\nContent-Length: %zu\r\n", blen);
    hl += snprintf(req + hl, sizeof req - (size_t)hl, "\r\n");
    if (hl <= 0 || (size_t)hl >= sizeof req) goto out;

    if (mbedtls_net_connect(&net, host, port, MBEDTLS_NET_PROTO_TCP) != 0) goto out;
    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0) goto out;
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_read_timeout(&conf, 10000);
    if (mbedtls_ssl_setup(&ssl, &conf) != 0 || mbedtls_ssl_set_hostname(&ssl, host) != 0) goto out;
    mbedtls_ssl_set_bio(&ssl, &net, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout);
    int r;
    while ((r = mbedtls_ssl_handshake(&ssl)) != 0)
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) goto out;
    if (tls_write_all(&ssl, req, (size_t)hl) || (body && tls_write_all(&ssl, body, blen))) goto out;

    buf = malloc(cap);
    if (!buf) goto out;
    size_t got = 0;
    for (;;) {
        if (got + 1 >= cap) break;
        r = mbedtls_ssl_read(&ssl, (unsigned char *)buf + got, cap - 1 - got);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) break; /* close_notify, EOF or timeout: the reply is whatever arrived */
        got += (size_t)r;
    }
    buf[got] = 0;
    if (strncmp(buf, "HTTP/1.", 7) != 0 || got < 12) goto out;
    *status = atoi(buf + 9);
    char *hdr_end = strstr(buf, "\r\n\r\n");
    if (!hdr_end) goto out;
    *hdr_end = 0;
    char *b = hdr_end + 4;
    size_t bn = got - (size_t)(b - buf);
    for (char *h = buf; *h; h++) *h = (*h >= 'A' && *h <= 'Z') ? (char)(*h + 32) : *h;
    if (strstr(buf, "transfer-encoding: chunked")) bn = dechunk(b, bn);
    snprintf(resp, resp_n, "%.*s", (int)bn, b);
    rc = *status > 0 ? 0 : -1;
out:
    free(buf);
    mbedtls_ssl_close_notify(&ssl);
    mbedtls_net_free(&net); mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca); mbedtls_ctr_drbg_free(&drbg); mbedtls_entropy_free(&ent);
    return rc;
}
