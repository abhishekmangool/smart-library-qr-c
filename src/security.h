#ifndef SECURITY_H
#define SECURITY_H

#include <stddef.h>

/*
 * security.h
 * ----------
 * Security primitives for SmartLib Desk C backend:
 *  - Salted iterated SHA-256 password hashing & constant-time verification
 *  - CSPRNG token generation (CryptGenRandom on Windows, /dev/urandom on POSIX)
 *  - Per-IP rate limiting for login brute-force and API flood protection
 *  - Security audit logging (stderr + database/security.log)
 */

#define RATE_BUCKET_API   0
#define RATE_BUCKET_LOGIN 1

/* Initialize admin credential hash (from env vars or demo default) and audit log. */
void security_init(void);

/* Verify administrator username & password using constant-time & salted KDF check. */
int security_verify_admin_login(const char *username, const char *password);

/* Return configured admin display username. */
const char *security_admin_username(void);

/* Generate `hex_len` random hex characters (CSPRNG). `out_size` must be > hex_len. */
int security_random_hex(char *out, size_t out_size, size_t hex_len);

/* Constant-time string equality check (returns 1 if equal, 0 otherwise). */
int security_constant_time_eq(const char *a, const char *b);

/* Check per-IP rate limit. Returns 1 if allowed, 0 if blocked (sets *retry_after). */
int security_check_rate_limit(const char *ip, int bucket, int *retry_after);

/* Record a failed login attempt for `ip` (for brute-force throttling). */
void security_record_login_failure(const char *ip);

/* Clear failed login counter for `ip` after successful login. */
void security_reset_login_failures(const char *ip);

/* Log a security event with timestamp, client IP, and detail. */
void security_log_event(const char *event_type, const char *ip, const char *detail);

/* Returns 1 if APP_ENV=production, 0 otherwise. */
int security_is_production(void);

#endif /* SECURITY_H */
