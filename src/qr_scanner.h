#ifndef QR_SCANNER_H
#define QR_SCANNER_H

#include <stddef.h>

/*
 * qr_scanner.h
 * ------------
 * C-side QR token validation, sanitization, and duplicate-scan cooldown module.
 * The browser webcam captures frames and jsQR extracts the raw token string,
 * which is sent to the C backend where this module validates the token format
 * and prevents repeated entries while a card remains in front of the camera.
 */

#define QR_DEFAULT_COOLDOWN_SECONDS 15

typedef enum {
    QR_VALID = 0,
    QR_EMPTY = 1,
    QR_INVALID_FORMAT = 2,
    QR_DUPLICATE_COOLDOWN = 3
} QrValidationResult;

/* Initialize QR scanner module with a duplicate-suppression cooldown window. */
void qr_scanner_init(int cooldown_seconds);

/* Return the configured cooldown window in seconds. */
int qr_scanner_get_cooldown_seconds(void);

/*
 * Validate and trim a raw decoded QR token.
 * Rules: length 4..48, only ASCII letters, digits, '-' and '_'.
 * Rejects personal data payloads (spaces, JSON, commas, etc.).
 */
QrValidationResult qr_scanner_validate_token(const char *raw_token,
                                             char *clean_token,
                                             size_t clean_size);

/*
 * Check if `token` was recently recorded within the cooldown window.
 * Returns 1 if duplicate (setting *remaining_seconds), 0 otherwise.
 */
int qr_scanner_is_duplicate(const char *token, int *remaining_seconds);

/* Record the current timestamp for `token` after a successful database insert. */
void qr_scanner_record_scan(const char *token);

#endif /* QR_SCANNER_H */
