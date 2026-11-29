#include "report.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psa/crypto.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>

size_t og_json_escape(char *out, size_t cap, const char *s) {
    size_t n = 0;
    if (!cap) return 0;
    for (; *s && n + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c == '\n') { out[n++] = '\\'; out[n++] = 'n'; }
        else if (c == '\r') { out[n++] = '\\'; out[n++] = 'r'; }
        else if (c == '\t') { out[n++] = '\\'; out[n++] = 't'; }
        else if (c < 0x20) n += (size_t)snprintf(out + n, 7, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    out[n] = 0;
    return n;
}

static int write_all(mbedtls_ssl_context *ssl, const char *p, size_t len) {
    while (len) {
        int r = mbedtls_ssl_write(ssl, (const unsigned char *)p, len);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) return -1;
        p += r; len -= (size_t)r;
    }
    return 0;
}

int og_report_upload(const char *host, const char *app, const char *version, const char *kind,
                     const char *device, const char *log, const char *const *ca_paths) {
    int rc = -1;
    mbedtls_net_context net; mbedtls_ssl_context ssl; mbedtls_ssl_config conf;
    mbedtls_x509_crt ca; mbedtls_entropy_context ent; mbedtls_ctr_drbg_context drbg;
    char *body = NULL, *req = NULL;
    mbedtls_net_init(&net); mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca); mbedtls_entropy_init(&ent); mbedtls_ctr_drbg_init(&drbg);

    if (psa_crypto_init() != PSA_SUCCESS) goto out;
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, (const unsigned char *)"og", 2) != 0) goto out;
    int loaded = 0;
    for (int i = 0; ca_paths && ca_paths[i]; i++)
        if (mbedtls_x509_crt_parse_path(&ca, ca_paths[i]) >= 0 || mbedtls_x509_crt_parse_file(&ca, ca_paths[i]) == 0) loaded = 1;
    if (!loaded || ca.version == 0) { rc = -2; goto out; } /* fail closed: never send without verifying the server */

    size_t cap = strlen(log) * 6 + 1024;
    body = malloc(cap); req = malloc(cap + 512);
    if (!body || !req) goto out;
    char a[128], v[160], k[64], d[600];
    og_json_escape(a, sizeof a, app); og_json_escape(v, sizeof v, version); og_json_escape(k, sizeof k, kind);
    og_json_escape(d, sizeof d, device);
    int n = snprintf(body, cap, "{\"app\":\"%s\",\"version\":\"%s\",\"kind\":\"%s\",\"device\":\"%s\",\"log\":\"", a, v, k, d);
    n += (int)og_json_escape(body + n, cap - (size_t)n - 4, log);
    n += snprintf(body + n, 4, "\"}");
    int hl = snprintf(req, cap + 512,
        "POST /api/v1/client-logs HTTP/1.1\r\nHost: %s\r\nUser-Agent: redgarden-android-reporter/1\r\n"
        "Content-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", host, n);

    if (mbedtls_net_connect(&net, host, "443", MBEDTLS_NET_PROTO_TCP) != 0) { rc = -3; goto out; }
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
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) { rc = -4; goto out; }
    if (write_all(&ssl, req, (size_t)hl) || write_all(&ssl, body, (size_t)n)) { rc = -5; goto out; }
    char resp[256]; size_t got = 0;
    while (got < sizeof resp - 1) {
        r = mbedtls_ssl_read(&ssl, (unsigned char *)resp + got, sizeof resp - 1 - got);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) break;
        got += (size_t)r;
        if (memchr(resp, '\n', got)) break;
    }
    resp[got] = 0;
    rc = (strncmp(resp, "HTTP/1.1 200", 12) == 0 || strncmp(resp, "HTTP/1.0 200", 12) == 0) ? 0 : -6;
out:
    free(body); free(req);
    mbedtls_ssl_close_notify(&ssl);
    mbedtls_net_free(&net); mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca); mbedtls_ctr_drbg_free(&drbg); mbedtls_entropy_free(&ent);
    return rc;
}
