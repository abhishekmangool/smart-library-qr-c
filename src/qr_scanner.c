#include "qr_scanner.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MAX_RECENT_SCANS 128

typedef struct {
    char   token[64];
    time_t last_recorded_at;
    int    in_use;
} RecentScanSlot;

static RecentScanSlot g_recent_scans[MAX_RECENT_SCANS];
static int g_cooldown_seconds = QR_DEFAULT_COOLDOWN_SECONDS;

void qr_scanner_init(int cooldown_seconds) {
    memset(g_recent_scans, 0, sizeof(g_recent_scans));
    g_cooldown_seconds = (cooldown_seconds > 0) ? cooldown_seconds : QR_DEFAULT_COOLDOWN_SECONDS;
}

int qr_scanner_get_cooldown_seconds(void) {
    return g_cooldown_seconds;
}

QrValidationResult qr_scanner_validate_token(const char *raw_token,
                                             char *clean_token,
                                             size_t clean_size) {
    if (clean_token == NULL || clean_size < 2) {
        return QR_INVALID_FORMAT;
    }
    clean_token[0] = '\0';

    if (raw_token == NULL) {
        return QR_EMPTY;
    }

    /* Skip leading whitespace */
    const char *start = raw_token;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }

    size_t len = strlen(start);
    while (len > 0 && isspace((unsigned char)start[len - 1])) {
        len--;
    }

    if (len == 0) {
        return QR_EMPTY;
    }

    if (len < 4 || len > 48 || len >= clean_size) {
        return QR_INVALID_FORMAT;
    }

    /*
     * Enforce token-only payload rule:
     * Only alphanumeric characters, '-' and '_' are permitted.
     * Personal information, JSON objects, URLs, or SQL characters are rejected.
     */
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)start[i];
        if (!isalnum(c) && c != '-' && c != '_') {
            return QR_INVALID_FORMAT;
        }
        clean_token[i] = (char)toupper(c);
    }
    clean_token[len] = '\0';

    return QR_VALID;
}

int qr_scanner_is_duplicate(const char *token, int *remaining_seconds) {
    if (token == NULL || token[0] == '\0') {
        return 0;
    }

    time_t now = time(NULL);
    for (int i = 0; i < MAX_RECENT_SCANS; i++) {
        if (!g_recent_scans[i].in_use) {
            continue;
        }
        double elapsed = difftime(now, g_recent_scans[i].last_recorded_at);
        if (elapsed >= (double)g_cooldown_seconds) {
            g_recent_scans[i].in_use = 0;
            continue;
        }
        if (strcmp(g_recent_scans[i].token, token) == 0) {
            if (remaining_seconds != NULL) {
                int rem = g_cooldown_seconds - (int)elapsed;
                *remaining_seconds = (rem > 0) ? rem : 1;
            }
            return 1;
        }
    }

    return 0;
}

void qr_scanner_record_scan(const char *token) {
    if (token == NULL || token[0] == '\0') {
        return;
    }

    time_t now = time(NULL);
    int free_idx = -1;
    int oldest_idx = 0;

    for (int i = 0; i < MAX_RECENT_SCANS; i++) {
        if (g_recent_scans[i].in_use && strcmp(g_recent_scans[i].token, token) == 0) {
            g_recent_scans[i].last_recorded_at = now;
            return;
        }
        if (!g_recent_scans[i].in_use && free_idx == -1) {
            free_idx = i;
        }
        if (g_recent_scans[i].in_use &&
            g_recent_scans[i].last_recorded_at < g_recent_scans[oldest_idx].last_recorded_at) {
            oldest_idx = i;
        }
    }

    int slot = (free_idx != -1) ? free_idx : oldest_idx;
    snprintf(g_recent_scans[slot].token, sizeof(g_recent_scans[slot].token), "%s", token);
    g_recent_scans[slot].last_recorded_at = now;
    g_recent_scans[slot].in_use = 1;
}
