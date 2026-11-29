/* report.h -- upload one crash/diagnostic report to IDUNA's unified log over HTTPS (mbedTLS).
 * Portable C (host-testable). No credential: POST /api/v1/client-logs is a public, size- and rate-limited intake. */
#ifndef OG_REPORT_H
#define OG_REPORT_H
#include <stddef.h>

/* Returns 0 on HTTP 200. Negative = could not send (no CA certs, no network, TLS failure, non-200); the caller keeps
 * the report and retries next launch. ca_paths: NULL-terminated list of directories or files of PEM CA certs. */
int og_report_upload(const char *host, const char *app, const char *version, const char *kind,
                     const char *device, const char *log, const char *const *ca_paths);

/* Escape s as the body of a JSON string into out (always NUL-terminated); returns bytes written. */
size_t og_json_escape(char *out, size_t cap, const char *s);
#endif
