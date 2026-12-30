
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR   (-1)
#define closesocket    close
#endif

#include "server.h"
#include "library_db.h"
#include "qr_scanner.h"
#include "reports.h"
#include "security.h"
#include "student_lookup.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_REQUEST_SIZE   65536
#define MAX_JSON_RESPONSE  131072
#define MAX_SESSIONS       16
#define SESSION_TTL_SEC    28800 /* 8 hours */

typedef struct {
    char   token[65];
    char   csrf_token[33];
    char   username[64];
    time_t expires_at;
    int    active;
} AdminSession;

static volatile int g_running = 0;
static SOCKET g_listen_sock = INVALID_SOCKET;
static char g_frontend_dir[512] = "frontend";
static AdminSession g_sessions[MAX_SESSIONS];
static int g_req_is_https = 0;
static char g_req_client_ip[64] = "127.0.0.1";

/* -------------------------------------------------------------------------- */
/* Utility helpers                                                            */
/* -------------------------------------------------------------------------- */

static int str_casecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int str_ncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb) return ca - cb;
        if (a[i] == '\0') return 0;
    }
    return 0;
}

static void json_escape(const char *src, char *dst, size_t dst_size) {
    if (dst_size == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 2 < dst_size; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c == '\n') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\r') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = 'r';
        } else if (c == '\t') {
            if (j + 2 >= dst_size) break;
            dst[j++] = '\\';
            dst[j++] = 't';
        } else if (c < 0x20) {
            /* Skip other control characters */
        } else {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

static void url_decode(const char *src, char *dst, size_t dst_size) {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_size; i++) {
        if (src[i] == '+') {
            dst[j++] = ' ';
        } else if (src[i] == '%' &&
                   isxdigit((unsigned char)src[i + 1]) &&
                   isxdigit((unsigned char)src[i + 2])) {
            char hex[3] = { src[i + 1], src[i + 2], '\0' };
            dst[j++] = (char)strtol(hex, NULL, 16);
            i += 2;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static void get_query_param(const char *query, const char *key, char *out, size_t out_size) {
    out[0] = '\0';
    if (query == NULL || query[0] == '\0' || key == NULL) return;

    size_t key_len = strlen(key);
    const char *p = query;

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);

        const char *eq = memchr(p, '=', pair_len);
        if (eq != NULL) {
            size_t klen = (size_t)(eq - p);
            if (klen == key_len && strncmp(p, key, key_len) == 0) {
                char encoded[256];
                size_t vlen = pair_len - klen - 1;
                if (vlen >= sizeof(encoded)) vlen = sizeof(encoded) - 1;
                memcpy(encoded, eq + 1, vlen);
                encoded[vlen] = '\0';
                url_decode(encoded, out, out_size);
                return;
            }
        }
        if (amp == NULL) break;
        p = amp + 1;
    }
}

/* Extract a JSON string value for `"key": "value"` safely */
static int json_extract_string(const char *json, const char *key, char *out, size_t out_size) {
    if (json == NULL || key == NULL || out == NULL || out_size == 0) return -1;
    out[0] = '\0';

    char pattern[96];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);

    const char *p = json;
    while ((p = strstr(p, pattern)) != NULL) {
        const char *after_key = p + strlen(pattern);
        while (*after_key && isspace((unsigned char)*after_key)) after_key++;
        if (*after_key != ':') {
            p = after_key;
            continue;
        }
        after_key++;
        while (*after_key && isspace((unsigned char)*after_key)) after_key++;
        if (*after_key != '"') {
            return -1;
        }
        after_key++;

        size_t j = 0;
        while (*after_key != '\0' && *after_key != '"' && j + 1 < out_size) {
            if (*after_key == '\\' && after_key[1] != '\0') {
                after_key++;
                if (*after_key == 'n') out[j++] = '\n';
                else if (*after_key == 'r') out[j++] = '\r';
                else if (*after_key == 't') out[j++] = '\t';
                else out[j++] = *after_key;
                after_key++;
            } else {
                out[j++] = *after_key++;
            }
        }
        out[j] = '\0';
        return 0;
    }
    return -1;
}

/* -------------------------------------------------------------------------- */
/* Session management                                                         */
/* -------------------------------------------------------------------------- */

static void create_session(const char *username,
                           char *out_token, size_t token_size,
                           char *out_csrf, size_t csrf_size) {
    time_t now = time(NULL);
    int slot = 0;
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (!g_sessions[i].active || g_sessions[i].expires_at < now) {
            slot = i;
            break;
        }
    }

    security_random_hex(out_token, token_size, 48);
    security_random_hex(out_csrf, csrf_size, 32);
    memset(&g_sessions[slot], 0, sizeof(g_sessions[slot]));
    snprintf(g_sessions[slot].token, sizeof(g_sessions[slot].token), "%s", out_token);
    snprintf(g_sessions[slot].csrf_token, sizeof(g_sessions[slot].csrf_token), "%s", out_csrf);
    snprintf(g_sessions[slot].username, sizeof(g_sessions[slot].username), "%s", username);
    g_sessions[slot].expires_at = now + SESSION_TTL_SEC;
    g_sessions[slot].active = 1;
}

static void extract_cookie_sid(const char *cookie_header, char *out_sid, size_t out_size) {
    out_sid[0] = '\0';
    if (!cookie_header || cookie_header[0] == '\0') return;
    const char *p = strstr(cookie_header, "smartlib_sid=");
    if (!p) return;
    p += 13;
    size_t j = 0;
    while (*p && *p != ';' && *p != ' ' && j + 1 < out_size) {
        out_sid[j++] = *p++;
    }
    out_sid[j] = '\0';
}

/*
 * Validate session from HttpOnly cookie (`smartlib_sid`) or Bearer header.
 * Sets *out_used_cookie = 1 when authenticated via cookie (requiring CSRF check on POST).
 */
static int validate_session(const char *cookie_header, const char *auth_header,
                            char *out_csrf, size_t csrf_size, int *out_used_cookie) {
    char token[128] = {0};
    int used_cookie = 0;

    if (out_csrf && csrf_size > 0) out_csrf[0] = '\0';
    if (out_used_cookie) *out_used_cookie = 0;

    extract_cookie_sid(cookie_header, token, sizeof(token));
    if (token[0] != '\0') {
        used_cookie = 1;
    } else if (auth_header != NULL &&
               (strncmp(auth_header, "Bearer ", 7) == 0 || strncmp(auth_header, "bearer ", 7) == 0)) {
        const char *bt = auth_header + 7;
        while (*bt == ' ') bt++;
        snprintf(token, sizeof(token), "%s", bt);
    }

    if (token[0] == '\0') return 0;

    time_t now = time(NULL);
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (g_sessions[i].active) {
            if (g_sessions[i].expires_at < now) {
                g_sessions[i].active = 0;
                continue;
            }
            if (security_constant_time_eq(g_sessions[i].token, token)) {
                if (out_csrf && csrf_size > 0) {
                    snprintf(out_csrf, csrf_size, "%s", g_sessions[i].csrf_token);
                }
                if (out_used_cookie) *out_used_cookie = used_cookie;
                return 1;
            }
        }
    }
    return 0;
}

static void invalidate_session(const char *cookie_header, const char *auth_header) {
    char token[128] = {0};
    extract_cookie_sid(cookie_header, token, sizeof(token));
    if (token[0] == '\0' && auth_header != NULL &&
        (strncmp(auth_header, "Bearer ", 7) == 0 || strncmp(auth_header, "bearer ", 7) == 0)) {
        const char *bt = auth_header + 7;
        while (*bt == ' ') bt++;
        snprintf(token, sizeof(token), "%s", bt);
    }
    if (token[0] == '\0') return;
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (g_sessions[i].active && security_constant_time_eq(g_sessions[i].token, token)) {
            g_sessions[i].active = 0;
        }
    }
}

/* -------------------------------------------------------------------------- */
/* HTTP Response Helpers                                                      */
/* -------------------------------------------------------------------------- */

static int send_all(SOCKET sock, const char *data, int len) {
    int total = 0;
    while (total < len) {
        int sent = send(sock, data + total, len - total, 0);
        if (sent == SOCKET_ERROR || sent == 0) {
            return -1;
        }
        total += sent;
    }
    return 0;
}

static const char *status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 301: return "Moved Permanently";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 429: return "Too Many Requests";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        default:  return "OK";
    }
}

#define SECURITY_HEADERS \
    "X-Content-Type-Options: nosniff\r\n" \
    "X-Frame-Options: DENY\r\n" \
    "Referrer-Policy: strict-origin-when-cross-origin\r\n" \
    "Permissions-Policy: camera=(self), microphone=(), geolocation=()\r\n" \
    "Content-Security-Policy: default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'self'; form-action 'self'\r\n"

static void send_json_ex(SOCKET sock, int status_code, const char *extra_headers, const char *json_body) {
    int body_len = (int)strlen(json_body);
    char header[1536];
    const char *hsts = g_req_is_https ? "Strict-Transport-Security: max-age=31536000; includeSubDomains\r\n" : "";
    const char *extra = extra_headers ? extra_headers : "";
    int hlen = snprintf(
        header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: %d\r\n"
        "Cache-Control: no-store\r\n"
        SECURITY_HEADERS
        "%s%s"
        "Connection: close\r\n\r\n",
        status_code, status_text(status_code), body_len, hsts, extra);

    send_all(sock, header, hlen);
    send_all(sock, json_body, body_len);
}

static void send_json(SOCKET sock, int status_code, const char *json_body) {
    send_json_ex(sock, status_code, "", json_body);
}

static void send_json_error(SOCKET sock, int status_code, const char *code, const char *message) {
    char esc_code[64];
    char esc_msg[512];
    char body[768];
    json_escape(code, esc_code, sizeof(esc_code));
    json_escape(message, esc_msg, sizeof(esc_msg));
    snprintf(body, sizeof(body),
             "{\"success\":false,\"code\":\"%s\",\"message\":\"%s\"}",
             esc_code, esc_msg);
    send_json(sock, status_code, body);
}

static const char *mime_type_for_path(const char *path) {
    const char *dot = strrchr(path, '.');
    if (dot == NULL) return "application/octet-stream";
    if (str_casecmp(dot, ".html") == 0) return "text/html; charset=utf-8";
    if (str_casecmp(dot, ".css") == 0)  return "text/css; charset=utf-8";
    if (str_casecmp(dot, ".js") == 0)   return "application/javascript; charset=utf-8";
    if (str_casecmp(dot, ".svg") == 0)  return "image/svg+xml";
    if (str_casecmp(dot, ".png") == 0)  return "image/png";
    if (str_casecmp(dot, ".json") == 0) return "application/json; charset=utf-8";
    return "application/octet-stream";
}

static void serve_static_file(SOCKET sock, const char *url_path) {
    const char *rel = url_path;
    if (strcmp(rel, "/") == 0) {
        rel = "/index.html";
    }

    /* Block directory traversal, backslashes, and hidden dotfiles */
    if (strstr(rel, "..") != NULL || strchr(rel, '\\') != NULL || strstr(rel, "/.") != NULL) {
        security_log_event("EXPOSED_FILE_BLOCKED", g_req_client_ip, rel);
        send_json_error(sock, 403, "FORBIDDEN", "Invalid file path.");
        return;
    }

    char fs_path[768];
    snprintf(fs_path, sizeof(fs_path), "%s%s", g_frontend_dir, rel);

    FILE *fp = fopen(fs_path, "rb");
    if (fp == NULL) {
        send_json_error(sock, 404, "NOT_FOUND", "Requested resource was not found.");
        return;
    }

    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (file_size < 0 || file_size > 4 * 1024 * 1024) {
        fclose(fp);
        send_json_error(sock, 500, "FILE_ERROR", "Unable to read static asset.");
        return;
    }

    char *buf = (char *)malloc((size_t)file_size + 1);
    if (buf == NULL) {
        fclose(fp);
        send_json_error(sock, 500, "OOM", "Out of memory serving static asset.");
        return;
    }

    size_t bytes_read = fread(buf, 1, (size_t)file_size, fp);
    fclose(fp);

    char header[1536];
    const char *hsts = g_req_is_https ? "Strict-Transport-Security: max-age=31536000; includeSubDomains\r\n" : "";
    int hlen = snprintf(
        header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lu\r\n"
        "Cache-Control: no-store\r\n"
        SECURITY_HEADERS
        "%s"
        "Connection: close\r\n\r\n",
        mime_type_for_path(fs_path),
        (unsigned long)bytes_read,
        hsts);

    send_all(sock, header, hlen);
    if (bytes_read > 0) {
        send_all(sock, buf, (int)bytes_read);
    }
    free(buf);
}

/* -------------------------------------------------------------------------- */
/* API Route Handlers                                                         */
/* -------------------------------------------------------------------------- */

static void append_student_json(char *buf, size_t buf_size, size_t *pos, const StudentRecord *s) {
    char esc_ref[64], esc_name[256], esc_adm[64], esc_dept[128], esc_cls[64];
    json_escape(s->student_reference, esc_ref,  sizeof(esc_ref));
    json_escape(s->student_name,      esc_name, sizeof(esc_name));
    json_escape(s->admission_number,  esc_adm,  sizeof(esc_adm));
    json_escape(s->department,        esc_dept, sizeof(esc_dept));
    json_escape(s->class_section,     esc_cls,  sizeof(esc_cls));

    int n = snprintf(
        buf + *pos, buf_size - *pos,
        "{\"student_reference\":\"%s\",\"student_name\":\"%s\","
        "\"admission_number\":\"%s\",\"department\":\"%s\","
        "\"class_section\":\"%s\",\"is_active\":%s}",
        esc_ref, esc_name, esc_adm, esc_dept, esc_cls,
        s->is_active ? "true" : "false");
    if (n > 0 && *pos + (size_t)n < buf_size) {
        *pos += (size_t)n;
    }
}

static void append_enriched_visit_json(char *buf, size_t buf_size, size_t *pos, const EnrichedVisit *v) {
    char esc_ref[64], esc_name[256], esc_adm[64], esc_dept[128];
    char esc_cls[64], esc_ts[64], esc_stn[64], esc_mth[48];
    json_escape(v->student_reference, esc_ref,  sizeof(esc_ref));
    json_escape(v->student_name,      esc_name, sizeof(esc_name));
    json_escape(v->admission_number,  esc_adm,  sizeof(esc_adm));
    json_escape(v->department,        esc_dept, sizeof(esc_dept));
    json_escape(v->class_section,     esc_cls,  sizeof(esc_cls));
    json_escape(v->entry_timestamp,   esc_ts,   sizeof(esc_ts));
    json_escape(v->scan_station,      esc_stn,  sizeof(esc_stn));
    json_escape(v->entry_method,      esc_mth,  sizeof(esc_mth));

    int n = snprintf(
        buf + *pos, buf_size - *pos,
        "{\"visit_id\":%d,\"student_reference\":\"%s\",\"student_name\":\"%s\","
        "\"admission_number\":\"%s\",\"department\":\"%s\",\"class_section\":\"%s\","
        "\"entry_timestamp\":\"%s\",\"scan_station\":\"%s\",\"entry_method\":\"%s\"}",
        v->visit_id, esc_ref, esc_name, esc_adm, esc_dept, esc_cls, esc_ts, esc_stn, esc_mth);
    if (n > 0 && *pos + (size_t)n < buf_size) {
        *pos += (size_t)n;
    }
}

static void handle_login(SOCKET sock, const char *body) {
    int retry_after = 0;
    if (!security_check_rate_limit(g_req_client_ip, RATE_BUCKET_LOGIN, &retry_after)) {
        security_log_event("LOGIN_RATE_LIMIT", g_req_client_ip, "Too many failed login attempts");
        char extra[64];
        snprintf(extra, sizeof(extra), "Retry-After: %d\r\n", retry_after);
        send_json_ex(sock, 429, extra,
                     "{\"success\":false,\"code\":\"RATE_LIMITED\","
                     "\"message\":\"Too many failed login attempts. Please wait 60 seconds.\"}");
        return;
    }

    char username[64];
    char password[64];
    if (json_extract_string(body, "username", username, sizeof(username)) != 0 ||
        json_extract_string(body, "password", password, sizeof(password)) != 0) {
        send_json_error(sock, 400, "INVALID_REQUEST", "Username and password are required.");
        return;
    }

    if (strlen(username) < 2 || strlen(username) > 32 || strlen(password) > 64) {
        send_json_error(sock, 400, "INVALID_INPUT", "Invalid username or password length.");
        return;
    }

    if (!security_verify_admin_login(username, password)) {
        security_record_login_failure(g_req_client_ip);
        security_log_event("LOGIN_FAILED", g_req_client_ip, username);
        send_json_error(sock, 401, "INVALID_CREDENTIALS", "Invalid administrator username or password.");
        return;
    }

    security_reset_login_failures(g_req_client_ip);

    char session_token[65];
    char csrf_token[33];
    create_session(security_admin_username(),
                   session_token, sizeof(session_token),
                   csrf_token, sizeof(csrf_token));

    char cookie_hdr[256];
    snprintf(cookie_hdr, sizeof(cookie_hdr),
             "Set-Cookie: smartlib_sid=%s; Path=/; HttpOnly; SameSite=Strict%s\r\n",
             session_token,
             g_req_is_https ? "; Secure" : "");

    char esc_user[128];
    json_escape(security_admin_username(), esc_user, sizeof(esc_user));

    char resp[512];
    snprintf(resp, sizeof(resp),
             "{\"success\":true,\"token\":\"%s\",\"csrf_token\":\"%s\","
             "\"admin\":{\"username\":\"%s\",\"role\":\"Library Administrator\"}}",
             session_token, csrf_token, esc_user);
    send_json_ex(sock, 200, cookie_hdr, resp);
}

static void handle_health(SOCKET sock) {
    char esc_mode[128];
    json_escape(student_lookup_mode_name(), esc_mode, sizeof(esc_mode));
    char resp[512];
    snprintf(resp, sizeof(resp),
             "{\"status\":\"ok\",\"library_db\":%s,\"student_lookup\":%s,"
             "\"lookup_mode\":\"%s\",\"cooldown_seconds\":%d}",
             library_db_is_available() ? "true" : "false",
             student_lookup_is_available() ? "true" : "false",
             esc_mode,
             qr_scanner_get_cooldown_seconds());
    send_json(sock, 200, resp);
}

static void process_student_entry(SOCKET sock,
                                  const StudentRecord *student,
                                  const char *cooldown_key,
                                  const char *entry_method) {
    VisitRecord visit;
    char db_err[256];
    if (library_db_record_visit(student->student_reference,
                                "MAIN_DESK_01",
                                entry_method,
                                &visit,
                                db_err,
                                sizeof(db_err)) != 0) {
        send_json_error(sock, 500, "DB_WRITE_FAILED",
                        "Failed to record visit in library database. Entry NOT saved.");
        return;
    }

    /* Record cooldown ONLY after the database insert succeeds */
    qr_scanner_record_scan(cooldown_key);

    char *resp = (char *)malloc(4096);
    if (resp == NULL) {
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    size_t pos = 0;
    pos += (size_t)snprintf(resp + pos, 4096 - pos,
                            "{\"success\":true,\"message\":\"Entry recorded successfully.\","
                            "\"visit\":{\"visit_id\":%d,\"entry_timestamp\":\"%s\","
                            "\"scan_station\":\"%s\",\"entry_method\":\"%s\"},\"student\":",
                            visit.visit_id, visit.entry_timestamp,
                            visit.scan_station, visit.entry_method);
    append_student_json(resp, 4096, &pos, student);
    snprintf(resp + pos, 4096 - pos, "}");

    send_json(sock, 200, resp);
    free(resp);
}

static void handle_scan(SOCKET sock, const char *body) {
    char raw_token[256];
    if (json_extract_string(body, "token", raw_token, sizeof(raw_token)) != 0) {
        send_json_error(sock, 400, "MISSING_TOKEN", "No QR token provided in request.");
        return;
    }

    char clean_token[64];
    QrValidationResult vres = qr_scanner_validate_token(raw_token, clean_token, sizeof(clean_token));
    if (vres == QR_EMPTY) {
        send_json_error(sock, 400, "EMPTY_TOKEN", "Scanned QR token is empty.");
        return;
    }
    if (vres == QR_INVALID_FORMAT) {
        security_log_event("INVALID_TOKEN_REJECTED", g_req_client_ip, "Rejected non-token QR payload");
        send_json_error(sock, 400, "INVALID_TOKEN_FORMAT",
                        "Invalid QR code format. QR codes must contain only a unique ID token (4-48 alphanumeric/-/_ chars).");
        return;
    }

    int rem_sec = 0;
    if (qr_scanner_is_duplicate(clean_token, &rem_sec)) {
        StudentRecord dup_student;
        LookupStatus st = student_lookup_by_token(clean_token, &dup_student);
        char resp[1024];
        if (st == LOOKUP_OK) {
            char esc_name[256];
            json_escape(dup_student.student_name, esc_name, sizeof(esc_name));
            snprintf(resp, sizeof(resp),
                     "{\"success\":false,\"code\":\"DUPLICATE_SCAN\","
                     "\"message\":\"Entry already recorded for %s (%ds cooldown remaining).\","
                     "\"cooldown_remaining\":%d}",
                     esc_name, rem_sec, rem_sec);
        } else {
            snprintf(resp, sizeof(resp),
                     "{\"success\":false,\"code\":\"DUPLICATE_SCAN\","
                     "\"message\":\"Entry already recorded (%ds cooldown remaining).\","
                     "\"cooldown_remaining\":%d}",
                     rem_sec, rem_sec);
        }
        send_json(sock, 409, resp);
        return;
    }

    StudentRecord student;
    LookupStatus st = student_lookup_by_token(clean_token, &student);

    if (st == LOOKUP_BACKEND_UNAVAILABLE) {
        send_json_error(sock, 503, "LOOKUP_UNAVAILABLE",
                        "Student lookup database/API is unavailable. Entry NOT recorded.");
        return;
    }
    if (st == LOOKUP_NOT_FOUND) {
        send_json_error(sock, 404, "UNKNOWN_TOKEN",
                        "Unknown QR token. No matching student found in authorised records.");
        return;
    }
    if (st == LOOKUP_INACTIVE) {
        char *resp = (char *)malloc(2048);
        if (resp) {
            size_t pos = 0;
            pos += (size_t)snprintf(resp + pos, 2048 - pos,
                                    "{\"success\":false,\"code\":\"INACTIVE_STUDENT\","
                                    "\"message\":\"Student record is INACTIVE. Entry rejected.\",\"student\":");
            append_student_json(resp, 2048, &pos, &student);
            snprintf(resp + pos, 2048 - pos, "}");
            send_json(sock, 403, resp);
            free(resp);
        } else {
            send_json_error(sock, 403, "INACTIVE_STUDENT", "Student record is INACTIVE. Entry rejected.");
        }
        return;
    }

    process_student_entry(sock, &student, clean_token, "QR_SCAN");
}

static void handle_manual_entry(SOCKET sock, const char *body) {
    char raw_adm[64];
    if (json_extract_string(body, "admission_no", raw_adm, sizeof(raw_adm)) != 0) {
        send_json_error(sock, 400, "MISSING_ADMISSION_NO", "Admission number is required.");
        return;
    }

    char clean_adm[48];
    QrValidationResult vres = qr_scanner_validate_token(raw_adm, clean_adm, sizeof(clean_adm));
    if (vres != QR_VALID) {
        send_json_error(sock, 400, "INVALID_ADMISSION_NO",
                        "Please enter a valid admission number (letters and digits only).");
        return;
    }

    char cooldown_key[64];
    snprintf(cooldown_key, sizeof(cooldown_key), "ADM_%s", clean_adm);

    int rem_sec = 0;
    if (qr_scanner_is_duplicate(cooldown_key, &rem_sec)) {
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "Entry already recorded for this student (%ds cooldown remaining).", rem_sec);
        send_json_error(sock, 409, "DUPLICATE_SCAN", msg);
        return;
    }

    StudentRecord student;
    LookupStatus st = student_lookup_by_admission(clean_adm, &student);

    if (st == LOOKUP_BACKEND_UNAVAILABLE) {
        send_json_error(sock, 503, "LOOKUP_UNAVAILABLE",
                        "Student lookup database/API is unavailable. Entry NOT recorded.");
        return;
    }
    if (st == LOOKUP_NOT_FOUND) {
        send_json_error(sock, 404, "STUDENT_NOT_FOUND",
                        "No student found with that admission number.");
        return;
    }
    if (st == LOOKUP_INACTIVE) {
        send_json_error(sock, 403, "INACTIVE_STUDENT",
                        "Student status is INACTIVE. Entry rejected.");
        return;
    }

    process_student_entry(sock, &student, cooldown_key, "MANUAL_FALLBACK");
}

static void handle_dashboard(SOCKET sock) {
    int total_today = 0;
    int unique_today = 0;
    if (library_db_get_today_counts(&total_today, &unique_today) != 0) {
        send_json_error(sock, 500, "DB_ERROR", "Unable to read dashboard counters from SQLite.");
        return;
    }

    EnrichedVisit recent[10];
    int recent_count = reports_get_entries("", "", 8, recent, 10);
    if (recent_count < 0) recent_count = 0;

    char *resp = (char *)malloc(MAX_JSON_RESPONSE);
    if (!resp) {
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    char esc_mode[128];
    json_escape(student_lookup_mode_name(), esc_mode, sizeof(esc_mode));

    size_t pos = 0;
    pos += (size_t)snprintf(
        resp + pos, MAX_JSON_RESPONSE - pos,
        "{\"success\":true,\"total_entries_today\":%d,\"unique_students_today\":%d,"
        "\"cooldown_seconds\":%d,\"library_db_available\":%s,"
        "\"student_lookup_available\":%s,\"lookup_mode\":\"%s\",\"recent_entries\":[",
        total_today, unique_today, qr_scanner_get_cooldown_seconds(),
        library_db_is_available() ? "true" : "false",
        student_lookup_is_available() ? "true" : "false",
        esc_mode);

    for (int i = 0; i < recent_count; i++) {
        if (i > 0 && pos + 2 < MAX_JSON_RESPONSE) resp[pos++] = ',';
        append_enriched_visit_json(resp, MAX_JSON_RESPONSE, &pos, &recent[i]);
    }
    snprintf(resp + pos, MAX_JSON_RESPONSE - pos, "]}");

    send_json(sock, 200, resp);
    free(resp);
}

static int is_valid_iso_date(const char *s) {
    if (!s || s[0] == '\0') return 1; /* Empty means no filter */
    if (strlen(s) != 10) return 0;
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            if (s[i] != '-') return 0;
        } else if (!isdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    return 1;
}

static void handle_entries(SOCKET sock, const char *query) {
    char q[128];
    char date_filter[32];
    char limit_str[16];
    get_query_param(query, "q", q, sizeof(q));
    get_query_param(query, "date", date_filter, sizeof(date_filter));
    get_query_param(query, "limit", limit_str, sizeof(limit_str));

    if (!is_valid_iso_date(date_filter)) {
        send_json_error(sock, 400, "INVALID_DATE", "Date filter must use YYYY-MM-DD format.");
        return;
    }
    if (strlen(q) > 64) q[64] = '\0';
    for (size_t i = 0; q[i] != '\0'; i++) {
        if ((unsigned char)q[i] < 0x20) q[i] = ' ';
    }

    int limit = atoi(limit_str);
    if (limit <= 0 || limit > 200) limit = 100;

    EnrichedVisit *entries = (EnrichedVisit *)calloc(200, sizeof(EnrichedVisit));
    char *resp = (char *)malloc(MAX_JSON_RESPONSE);
    if (!entries || !resp) {
        free(entries);
        free(resp);
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    int count = reports_get_entries(q, date_filter, limit, entries, 200);
    if (count < 0) {
        free(entries);
        free(resp);
        send_json_error(sock, 500, "DB_ERROR", "Failed to query entry history.");
        return;
    }

    size_t pos = 0;
    pos += (size_t)snprintf(resp + pos, MAX_JSON_RESPONSE - pos,
                            "{\"success\":true,\"count\":%d,\"entries\":[", count);
    for (int i = 0; i < count; i++) {
        if (i > 0 && pos + 2 < MAX_JSON_RESPONSE) resp[pos++] = ',';
        append_enriched_visit_json(resp, MAX_JSON_RESPONSE, &pos, &entries[i]);
    }
    snprintf(resp + pos, MAX_JSON_RESPONSE - pos, "]}");

    send_json(sock, 200, resp);
    free(entries);
    free(resp);
}

static void handle_reports(SOCKET sock, const char *query) {
    char days_str[16];
    get_query_param(query, "days", days_str, sizeof(days_str));
    int days = atoi(days_str);
    if (days <= 0 || days > 30) days = 7;

    int total_today = 0;
    int unique_today = 0;
    if (library_db_get_today_counts(&total_today, &unique_today) != 0) {
        send_json_error(sock, 500, "DB_ERROR", "Failed to fetch today's report counters.");
        return;
    }

    DailyStat daily[30];
    int daily_count = library_db_get_daily_stats(days, daily, 30);
    if (daily_count < 0) daily_count = 0;

    DepartmentStat depts[16];
    int dept_count = reports_get_department_breakdown(days, depts, 16);
    if (dept_count < 0) dept_count = 0;

    char *resp = (char *)malloc(MAX_JSON_RESPONSE);
    if (!resp) {
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    size_t pos = 0;
    pos += (size_t)snprintf(
        resp + pos, MAX_JSON_RESPONSE - pos,
        "{\"success\":true,\"days\":%d,\"total_entries_today\":%d,"
        "\"unique_students_today\":%d,\"daily_stats\":[",
        days, total_today, unique_today);

    for (int i = 0; i < daily_count; i++) {
        if (i > 0 && pos + 2 < MAX_JSON_RESPONSE) resp[pos++] = ',';
        pos += (size_t)snprintf(
            resp + pos, MAX_JSON_RESPONSE - pos,
            "{\"date\":\"%s\",\"total_entries\":%d,\"unique_students\":%d}",
            daily[i].date_str, daily[i].total_entries, daily[i].unique_students);
    }

    pos += (size_t)snprintf(resp + pos, MAX_JSON_RESPONSE - pos, "],\"departments\":[");
    for (int i = 0; i < dept_count; i++) {
        char esc_dept[128];
        json_escape(depts[i].department, esc_dept, sizeof(esc_dept));
        if (i > 0 && pos + 2 < MAX_JSON_RESPONSE) resp[pos++] = ',';
        pos += (size_t)snprintf(
            resp + pos, MAX_JSON_RESPONSE - pos,
            "{\"department\":\"%s\",\"count\":%d}",
            esc_dept, depts[i].count);
    }

    snprintf(resp + pos, MAX_JSON_RESPONSE - pos, "]}");
    send_json(sock, 200, resp);
    free(resp);
}

static void handle_demo_students(SOCKET sock) {
    StudentRecord students[32];
    int count = student_lookup_list_demo_students(students, 32);
    if (count < 0) {
        send_json_error(sock, 503, "DEMO_DB_UNAVAILABLE", "Demo student database is unavailable.");
        return;
    }

    char *resp = (char *)malloc(MAX_JSON_RESPONSE);
    if (!resp) {
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    size_t pos = 0;
    pos += (size_t)snprintf(
        resp + pos, MAX_JSON_RESPONSE - pos,
        "{\"success\":true,\"is_demo\":true,"
        "\"note\":\"Fictional sample student records for academic demonstration only.\","
        "\"students\":[");

    for (int i = 0; i < count; i++) {
        char esc_ref[64], esc_tok[128], esc_name[256], esc_adm[64], esc_dept[128], esc_cls[64];
        json_escape(students[i].student_reference, esc_ref,  sizeof(esc_ref));
        json_escape(students[i].qr_token,          esc_tok,  sizeof(esc_tok));
        json_escape(students[i].student_name,      esc_name, sizeof(esc_name));
        json_escape(students[i].admission_number,  esc_adm,  sizeof(esc_adm));
        json_escape(students[i].department,        esc_dept, sizeof(esc_dept));
        json_escape(students[i].class_section,     esc_cls,  sizeof(esc_cls));

        if (i > 0 && pos + 2 < MAX_JSON_RESPONSE) resp[pos++] = ',';
        pos += (size_t)snprintf(
            resp + pos, MAX_JSON_RESPONSE - pos,
            "{\"student_reference\":\"%s\",\"qr_token\":\"%s\",\"student_name\":\"%s\","
            "\"admission_number\":\"%s\",\"department\":\"%s\",\"class_section\":\"%s\","
            "\"is_active\":%s}",
            esc_ref, esc_tok, esc_name, esc_adm, esc_dept, esc_cls,
            students[i].is_active ? "true" : "false");
    }

    snprintf(resp + pos, MAX_JSON_RESPONSE - pos, "]}");
    send_json(sock, 200, resp);
    free(resp);
}

static void handle_source_code(SOCKET sock, const char *query) {
    static const char *allowed_files[] = {
        "src/main.c",
        "src/server.h",
        "src/server.c",
        "src/security.h",
        "src/security.c",
        "src/qr_scanner.h",
        "src/qr_scanner.c",
        "src/student_lookup.h",
        "src/student_lookup.c",
        "src/library_db.h",
        "src/library_db.c",
        "src/reports.h",
        "src/reports.c",
        "database/schema.sql",
        "database/seed_demo.sql",
        "Makefile"
    };
    size_t num_allowed = sizeof(allowed_files) / sizeof(allowed_files[0]);

    char req_file[64];
    get_query_param(query, "file", req_file, sizeof(req_file));

    if (req_file[0] == '\0') {
        char resp[1024];
        size_t pos = 0;
        pos += (size_t)snprintf(resp + pos, sizeof(resp) - pos, "{\"success\":true,\"files\":[");
        for (size_t i = 0; i < num_allowed; i++) {
            if (i > 0) pos += (size_t)snprintf(resp + pos, sizeof(resp) - pos, ",");
            pos += (size_t)snprintf(resp + pos, sizeof(resp) - pos, "\"%s\"", allowed_files[i]);
        }
        snprintf(resp + pos, sizeof(resp) - pos, "]}");
        send_json(sock, 200, resp);
        return;
    }

    const char *matched = NULL;
    for (size_t i = 0; i < num_allowed; i++) {
        if (strcmp(req_file, allowed_files[i]) == 0) {
            matched = allowed_files[i];
            break;
        }
    }
    if (matched == NULL) {
        send_json_error(sock, 404, "FILE_NOT_WHITELISTED", "Requested source file is not in the assignment viewer list.");
        return;
    }

    FILE *fp = fopen(matched, "rb");
    if (!fp) {
        send_json_error(sock, 404, "FILE_NOT_FOUND", "Source file could not be opened.");
        return;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 0 || sz > 60000) {
        fclose(fp);
        send_json_error(sock, 500, "FILE_TOO_LARGE", "Source file exceeds viewer buffer.");
        return;
    }

    char *raw = (char *)malloc((size_t)sz + 1);
    char *esc = (char *)malloc((size_t)sz * 2 + 128);
    char *resp = (char *)malloc((size_t)sz * 2 + 512);
    if (!raw || !esc || !resp) {
        free(raw); free(esc); free(resp); fclose(fp);
        send_json_error(sock, 500, "OOM", "Out of memory.");
        return;
    }

    size_t nread = fread(raw, 1, (size_t)sz, fp);
    raw[nread] = '\0';
    fclose(fp);

    json_escape(raw, esc, (size_t)sz * 2 + 128);
    snprintf(resp, (size_t)sz * 2 + 512,
             "{\"success\":true,\"file\":\"%s\",\"content\":\"%s\"}",
             matched, esc);
    send_json(sock, 200, resp);

    free(raw);
    free(esc);
    free(resp);
}

/* -------------------------------------------------------------------------- */
/* HTTP Request Parser & Dispatcher                                           */
/* -------------------------------------------------------------------------- */

static void extract_header_value(const char *req_buf, const char *header_end,
                                 const char *name, char *out, size_t out_size) {
    out[0] = '\0';
    size_t nlen = strlen(name);
    const char *line = strstr(req_buf, "\r\n");
    if (line) line += 2;
    while (line && line < header_end) {
        const char *eol = strstr(line, "\r\n");
        if (!eol || eol > header_end) break;
        if (str_ncasecmp(line, name, nlen) == 0 && line[nlen] == ':') {
            const char *val = line + nlen + 1;
            while (*val == ' ' && val < eol) val++;
            size_t vlen = (size_t)(eol - val);
            if (vlen >= out_size) vlen = out_size - 1;
            memcpy(out, val, vlen);
            out[vlen] = '\0';
            return;
        }
        line = eol + 2;
    }
}

static int is_same_origin(const char *origin, const char *host) {
    if (!origin || origin[0] == '\0') return 1; /* Non-browser / same-origin without Origin */
    if (!host || host[0] == '\0') return 0;
    const char *p = strstr(origin, "://");
    const char *origin_host = p ? (p + 3) : origin;
    return str_casecmp(origin_host, host) == 0;
}

static void format_ipv4(struct in_addr addr, char *out, size_t out_size) {
    unsigned long v = (unsigned long)ntohl(addr.s_addr);
    snprintf(out, out_size, "%lu.%lu.%lu.%lu",
             (v >> 24) & 0xfful, (v >> 16) & 0xfful,
             (v >> 8) & 0xfful, v & 0xfful);
}

static void handle_client(SOCKET client_sock) {
    /* Resolve peer IP for rate limiting and security audit logs */
    snprintf(g_req_client_ip, sizeof(g_req_client_ip), "127.0.0.1");
    struct sockaddr_in peer;
#ifdef _WIN32
    int peer_len = (int)sizeof(peer);
#else
    socklen_t peer_len = (socklen_t)sizeof(peer);
#endif
    if (getpeername(client_sock, (struct sockaddr *)&peer, &peer_len) == 0) {
        format_ipv4(peer.sin_addr, g_req_client_ip, sizeof(g_req_client_ip));
    }
    g_req_is_https = 0;

    char *req_buf = (char *)malloc(MAX_REQUEST_SIZE + 1);
    if (!req_buf) {
        closesocket(client_sock);
        return;
    }

    int total = 0;
    char *header_end = NULL;
    int content_length = 0;

    while (total < MAX_REQUEST_SIZE) {
        int n = recv(client_sock, req_buf + total, MAX_REQUEST_SIZE - total, 0);
        if (n <= 0) break;
        total += n;
        req_buf[total] = '\0';

        if (header_end == NULL) {
            header_end = strstr(req_buf, "\r\n\r\n");
            if (header_end != NULL) {
                const char *p = req_buf;
                while (p < header_end) {
                    const char *eol = strstr(p, "\r\n");
                    if (!eol || eol > header_end) break;
                    if (str_ncasecmp(p, "Content-Length:", 15) == 0) {
                        content_length = atoi(p + 15);
                    }
                    p = eol + 2;
                }
                if (content_length < 0 || content_length > MAX_REQUEST_SIZE - (int)(header_end - req_buf) - 4) {
                    send_json_error(client_sock, 413, "PAYLOAD_TOO_LARGE", "Request body exceeds maximum allowed size.");
                    free(req_buf);
                    closesocket(client_sock);
                    return;
                }
            }
        }

        if (header_end != NULL) {
            int headers_bytes = (int)(header_end - req_buf) + 4;
            if (total >= headers_bytes + content_length) {
                break;
            }
        }
    }

    if (total <= 0 || header_end == NULL) {
        free(req_buf);
        closesocket(client_sock);
        return;
    }

    char method[16] = {0};
    char raw_target[512] = {0};
    if (sscanf(req_buf, "%15s %511s", method, raw_target) != 2) {
        send_json_error(client_sock, 400, "BAD_REQUEST", "Malformed HTTP request line.");
        free(req_buf);
        closesocket(client_sock);
        return;
    }

    char xff[128], proto[32], host_hdr[128], origin_hdr[256];
    char auth_header[256], cookie_hdr[512], csrf_hdr[128];
    extract_header_value(req_buf, header_end, "X-Forwarded-For", xff, sizeof(xff));
    if (xff[0] != '\0') {
        char *comma = strchr(xff, ',');
        if (comma) *comma = '\0';
        snprintf(g_req_client_ip, sizeof(g_req_client_ip), "%s", xff);
    }
    extract_header_value(req_buf, header_end, "X-Forwarded-Proto", proto, sizeof(proto));
    extract_header_value(req_buf, header_end, "Host", host_hdr, sizeof(host_hdr));
    extract_header_value(req_buf, header_end, "Origin", origin_hdr, sizeof(origin_hdr));
    extract_header_value(req_buf, header_end, "Authorization", auth_header, sizeof(auth_header));
    extract_header_value(req_buf, header_end, "Cookie", cookie_hdr, sizeof(cookie_hdr));
    extract_header_value(req_buf, header_end, "X-CSRF-Token", csrf_hdr, sizeof(csrf_hdr));

    if (str_casecmp(proto, "https") == 0) {
        g_req_is_https = 1;
    } else if (str_casecmp(proto, "http") == 0 && host_hdr[0] != '\0') {
        /* Enforce HTTPS behind reverse proxy */
        char redir[768];
        int rlen = snprintf(redir, sizeof(redir),
                            "HTTP/1.1 301 Moved Permanently\r\n"
                            "Location: https://%s%s\r\n"
                            "Content-Length: 0\r\n"
                            "Connection: close\r\n\r\n",
                            host_hdr, raw_target);
        send_all(client_sock, redir, rlen);
        free(req_buf);
        closesocket(client_sock);
        return;
    }

    /* Split path and query string */
    char path[512] = {0};
    char query[512] = {0};
    const char *qmark = strchr(raw_target, '?');
    if (qmark != NULL) {
        size_t plen = (size_t)(qmark - raw_target);
        if (plen >= sizeof(path)) plen = sizeof(path) - 1;
        memcpy(path, raw_target, plen);
        path[plen] = '\0';
        snprintf(query, sizeof(query), "%s", qmark + 1);
    } else {
        snprintf(path, sizeof(path), "%s", raw_target);
    }

    const char *body = header_end + 4;

    if (strncmp(path, "/api/", 5) != 0) {
        if (strcmp(method, "GET") != 0) {
            send_json_error(client_sock, 405, "METHOD_NOT_ALLOWED", "Only GET is supported for static files.");
        } else {
            serve_static_file(client_sock, path);
        }
    } else {
        /* Global API rate limiting */
        int retry_after = 0;
        if (!security_check_rate_limit(g_req_client_ip, RATE_BUCKET_API, &retry_after)) {
            security_log_event("API_RATE_LIMIT", g_req_client_ip, path);
            char extra[64];
            snprintf(extra, sizeof(extra), "Retry-After: %d\r\n", retry_after);
            send_json_ex(client_sock, 429, extra,
                         "{\"success\":false,\"code\":\"RATE_LIMITED\",\"message\":\"Rate limit exceeded. Slow down requests.\"}");
            free(req_buf);
            closesocket(client_sock);
            return;
        }

        /* Restrict CORS / cross-origin POSTs */
        if (strcmp(method, "POST") == 0 && !is_same_origin(origin_hdr, host_hdr)) {
            security_log_event("CORS_ORIGIN_BLOCKED", g_req_client_ip, origin_hdr);
            send_json_error(client_sock, 403, "FORBIDDEN_ORIGIN", "Cross-origin POST requests are not allowed.");
            free(req_buf);
            closesocket(client_sock);
            return;
        }

        if (strcmp(path, "/api/health") == 0 && strcmp(method, "GET") == 0) {
            handle_health(client_sock);
        } else if (strcmp(path, "/api/source") == 0 && strcmp(method, "GET") == 0) {
            handle_source_code(client_sock, query);
        } else if (strcmp(path, "/api/login") == 0 && strcmp(method, "POST") == 0) {
            handle_login(client_sock, body);
        } else if (strcmp(path, "/api/logout") == 0 && strcmp(method, "POST") == 0) {
            invalidate_session(cookie_hdr, auth_header);
            char clr[160];
            snprintf(clr, sizeof(clr),
                     "Set-Cookie: smartlib_sid=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict%s\r\n",
                     g_req_is_https ? "; Secure" : "");
            send_json_ex(client_sock, 200, clr, "{\"success\":true,\"message\":\"Logged out.\"}");
        } else {
            char expected_csrf[33];
            int used_cookie = 0;
            if (!validate_session(cookie_hdr, auth_header, expected_csrf, sizeof(expected_csrf), &used_cookie)) {
                security_log_event("UNAUTHORIZED_ACCESS", g_req_client_ip, path);
                send_json_error(client_sock, 401, "UNAUTHORIZED", "Administrator login required.");
            } else if (used_cookie && strcmp(method, "POST") == 0 &&
                       !security_constant_time_eq(csrf_hdr, expected_csrf)) {
                security_log_event("CSRF_VALIDATION_FAILED", g_req_client_ip, path);
                send_json_error(client_sock, 403, "CSRF_FAILED", "Invalid or missing CSRF token.");
            } else if (strcmp(path, "/api/scan") == 0 && strcmp(method, "POST") == 0) {
                handle_scan(client_sock, body);
            } else if (strcmp(path, "/api/manual-entry") == 0 && strcmp(method, "POST") == 0) {
                handle_manual_entry(client_sock, body);
            } else if (strcmp(path, "/api/dashboard") == 0 && strcmp(method, "GET") == 0) {
                handle_dashboard(client_sock);
            } else if (strcmp(path, "/api/entries") == 0 && strcmp(method, "GET") == 0) {
                handle_entries(client_sock, query);
            } else if (strcmp(path, "/api/reports") == 0 && strcmp(method, "GET") == 0) {
                handle_reports(client_sock, query);
            } else if (strcmp(path, "/api/demo/students") == 0 && strcmp(method, "GET") == 0) {
                handle_demo_students(client_sock);
            } else {
                send_json_error(client_sock, 404, "NOT_FOUND", "API endpoint not found.");
            }
        }
    }

    free(req_buf);
    closesocket(client_sock);
}

int server_start(int port, const char *frontend_dir, int allow_lan) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[server] WSAStartup failed.\n");
        return -1;
    }
#endif

    if (frontend_dir && frontend_dir[0]) {
        snprintf(g_frontend_dir, sizeof(g_frontend_dir), "%s", frontend_dir);
    }
    memset(g_sessions, 0, sizeof(g_sessions));

    g_listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen_sock == INVALID_SOCKET) {
        fprintf(stderr, "[server] socket() failed.\n");
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    int opt = 1;
    setsockopt(g_listen_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(allow_lan ? INADDR_ANY : INADDR_LOOPBACK);
    addr.sin_port = htons((u_short)port);

    if (bind(g_listen_sock, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "[server] bind() on port %d failed.\n", port);
        closesocket(g_listen_sock);
        g_listen_sock = INVALID_SOCKET;
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    if (listen(g_listen_sock, 32) == SOCKET_ERROR) {
        fprintf(stderr, "[server] listen() failed.\n");
        closesocket(g_listen_sock);
        g_listen_sock = INVALID_SOCKET;
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    g_running = 1;
    printf("[server] Smart Library C Backend running at http://localhost:%d\n", port);
    if (allow_lan) {
        char hostname[256];
        if (gethostname(hostname, sizeof(hostname)) == 0) {
            struct addrinfo hints, *res = NULL, *p = NULL;
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            if (getaddrinfo(hostname, NULL, &hints, &res) == 0) {
                for (p = res; p != NULL; p = p->ai_next) {
                    struct sockaddr_in *ipv4 = (struct sockaddr_in *)p->ai_addr;
                    char ip_str[32];
                    format_ipv4(ipv4->sin_addr, ip_str, sizeof(ip_str));
                    printf("[server] LAN/Container bind URL: http://%s:%d\n", ip_str, port);
                }
                freeaddrinfo(res);
            }
        }
    }
    printf("[server] Serving static files from: %s\n", g_frontend_dir);
    printf("[server] Security: salted SHA-256 auth, HttpOnly/SameSite cookies, CSRF, rate-limit, CSP enabled\n");
    fflush(stdout);

    while (g_running) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(g_listen_sock, &readfds);

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 250000; /* 250ms poll for responsive shutdown */

        int ready = select((int)g_listen_sock + 1, &readfds, NULL, NULL, &tv);
        if (ready == SOCKET_ERROR) {
            if (!g_running) break;
            continue;
        }
        if (ready == 0) {
            continue;
        }

        SOCKET client_sock = accept(g_listen_sock, NULL, NULL);
        if (client_sock == INVALID_SOCKET) {
            continue;
        }

#ifdef _WIN32
        DWORD timeout_ms = 5000;
        setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout_ms, sizeof(timeout_ms));
#else
        struct timeval rcv_tv;
        rcv_tv.tv_sec = 5;
        rcv_tv.tv_usec = 0;
        setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO, &rcv_tv, sizeof(rcv_tv));
#endif
        handle_client(client_sock);
    }

    if (g_listen_sock != INVALID_SOCKET) {
        closesocket(g_listen_sock);
        g_listen_sock = INVALID_SOCKET;
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}

void server_stop(void) {
    g_running = 0;
    if (g_listen_sock != INVALID_SOCKET) {
        closesocket(g_listen_sock);
        g_listen_sock = INVALID_SOCKET;
    }
}
