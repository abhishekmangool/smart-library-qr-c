#include "security.h"

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KDF_ITERATIONS 10000
#define MAX_RATE_SLOTS 256
#define API_LIMIT_PER_MIN 60
#define LOGIN_FAIL_LIMIT_PER_MIN 5
#define SECURITY_LOG_PATH "database/security.log"

/* -------------------------------------------------------------------------- */
/* Minimal, self-contained SHA-256 (FIPS 180-4)                               */
/* -------------------------------------------------------------------------- */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  data[64];
    size_t   datalen;
} Sha256Ctx;

static const uint32_t K256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_transform(Sha256Ctx *ctx, const uint8_t data[64]) {
    uint32_t m[64];
    for (int i = 0, j = 0; i < 16; i++, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) | ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) | ((uint32_t)data[j + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROTR(m[i - 15], 7) ^ ROTR(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = ROTR(m[i - 2], 17) ^ ROTR(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + K256[i] + m[i];
        uint32_t S0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;

        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(Sha256Ctx *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
}

static void sha256_update(Sha256Ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final(Sha256Ctx *ctx, uint8_t hash[32]) {
    size_t i = ctx->datalen;
    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80;
        while (i < 56) ctx->data[i++] = 0x00;
    } else {
        ctx->data[i++] = 0x80;
        while (i < 64) ctx->data[i++] = 0x00;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += ctx->datalen * 8;
    ctx->data[63] = (uint8_t)(ctx->bitlen);
    ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
    ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
    ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
    ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
    ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
    ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
    ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
    sha256_transform(ctx, ctx->data);

    for (int j = 0; j < 8; j++) {
        hash[j * 4 + 0] = (uint8_t)((ctx->state[j] >> 24) & 0xff);
        hash[j * 4 + 1] = (uint8_t)((ctx->state[j] >> 16) & 0xff);
        hash[j * 4 + 2] = (uint8_t)((ctx->state[j] >> 8) & 0xff);
        hash[j * 4 + 3] = (uint8_t)(ctx->state[j] & 0xff);
    }
}

/* -------------------------------------------------------------------------- */
/* State & Helpers                                                            */
/* -------------------------------------------------------------------------- */

static char g_admin_user[64] = "admin";
static char g_admin_salt[33] = {0};
static char g_admin_hash[65] = {0};
static int  g_is_prod = 0;

typedef struct {
    char   ip[64];
    time_t api_window_start;
    int    api_count;
    time_t login_window_start;
    int    login_fail_count;
    int    in_use;
} RateSlot;

static RateSlot g_rate_slots[MAX_RATE_SLOTS];

int security_random_hex(char *out, size_t out_size, size_t hex_len) {
    static const char hex[] = "0123456789abcdef";
    if (!out || out_size <= hex_len || hex_len == 0 || hex_len > 128) {
        return -1;
    }

    size_t byte_len = (hex_len + 1) / 2;
    uint8_t raw[64];
    int ok = 0;

#ifdef _WIN32
    HCRYPTPROV hProv = 0;
    if (CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        if (CryptGenRandom(hProv, (DWORD)byte_len, raw)) {
            ok = 1;
        }
        CryptReleaseContext(hProv, 0);
    }
#else
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        ssize_t n = read(fd, raw, byte_len);
        close(fd);
        if (n == (ssize_t)byte_len) ok = 1;
    }
#endif

    if (!ok) {
        /* Fallback only if OS CSPRNG fails */
        srand((unsigned int)(time(NULL) ^ (unsigned long)clock()));
        for (size_t i = 0; i < byte_len; i++) {
            raw[i] = (uint8_t)(rand() & 0xff);
        }
    }

    for (size_t i = 0; i < hex_len; i++) {
        uint8_t b = raw[i / 2];
        out[i] = (i % 2 == 0) ? hex[(b >> 4) & 0x0f] : hex[b & 0x0f];
    }
    out[hex_len] = '\0';
    return 0;
}

int security_constant_time_eq(const char *a, const char *b) {
    if (a == NULL || b == NULL) return 0;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t max_l = (la > lb) ? la : lb;
    unsigned char diff = (unsigned char)(la ^ lb);

    for (size_t i = 0; i < max_l; i++) {
        unsigned char ca = (i < la) ? (unsigned char)a[i] : 0;
        unsigned char cb = (i < lb) ? (unsigned char)b[i] : 0;
        diff |= (unsigned char)(ca ^ cb);
    }
    return diff == 0 ? 1 : 0;
}

static void derive_password_hash(const char *salt, const char *password, char out_hex[65]) {
    uint8_t digest[32];
    Sha256Ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t *)salt, strlen(salt));
    sha256_update(&ctx, (const uint8_t *)":", 1);
    sha256_update(&ctx, (const uint8_t *)password, strlen(password));
    sha256_final(&ctx, digest);

    for (int i = 1; i < KDF_ITERATIONS; i++) {
        sha256_init(&ctx);
        sha256_update(&ctx, digest, sizeof(digest));
        sha256_update(&ctx, (const uint8_t *)salt, strlen(salt));
        sha256_final(&ctx, digest);
    }

    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out_hex[i * 2 + 0] = hex[(digest[i] >> 4) & 0x0f];
        out_hex[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    out_hex[64] = '\0';
}

void security_init(void) {
    memset(g_rate_slots, 0, sizeof(g_rate_slots));

    const char *app_env = getenv("APP_ENV");
    if (app_env && strcmp(app_env, "production") == 0) {
        g_is_prod = 1;
    }

    const char *env_user = getenv("ADMIN_USERNAME");
    if (env_user && strlen(env_user) >= 2 && strlen(env_user) < sizeof(g_admin_user)) {
        snprintf(g_admin_user, sizeof(g_admin_user), "%s", env_user);
    } else {
        snprintf(g_admin_user, sizeof(g_admin_user), "admin");
    }

    const char *env_hash = getenv("ADMIN_PASSWORD_HASH");
    if (env_hash && strchr(env_hash, ':') != NULL) {
        const char *colon = strchr(env_hash, ':');
        size_t slen = (size_t)(colon - env_hash);
        if (slen >= 8 && slen < sizeof(g_admin_salt) && strlen(colon + 1) == 64) {
            memcpy(g_admin_salt, env_hash, slen);
            g_admin_salt[slen] = '\0';
            snprintf(g_admin_hash, sizeof(g_admin_hash), "%s", colon + 1);
            return;
        }
    }

    const char *env_pass = getenv("ADMIN_PASSWORD");
    const char *initial_pass = (env_pass && env_pass[0]) ? env_pass : "library2026";
    if (!env_pass && g_is_prod) {
        security_log_event("CONFIG_WARNING", "localhost",
                           "APP_ENV=production without ADMIN_PASSWORD or ADMIN_PASSWORD_HASH; using demo fallback.");
    }

    security_random_hex(g_admin_salt, sizeof(g_admin_salt), 32);
    derive_password_hash(g_admin_salt, initial_pass, g_admin_hash);
}

int security_verify_admin_login(const char *username, const char *password) {
    if (!username || !password || username[0] == '\0' || password[0] == '\0') {
        return 0;
    }
    int user_ok = security_constant_time_eq(username, g_admin_user);
    char candidate_hash[65];
    derive_password_hash(g_admin_salt, password, candidate_hash);
    int pass_ok = security_constant_time_eq(candidate_hash, g_admin_hash);
    memset(candidate_hash, 0, sizeof(candidate_hash));
    return (user_ok && pass_ok) ? 1 : 0;
}

const char *security_admin_username(void) {
    return g_admin_user;
}

int security_is_production(void) {
    return g_is_prod;
}

static RateSlot *find_or_alloc_slot(const char *ip, time_t now) {
    const char *key = (ip && ip[0]) ? ip : "unknown";
    int free_idx = -1;
    int oldest_idx = 0;

    for (int i = 0; i < MAX_RATE_SLOTS; i++) {
        if (g_rate_slots[i].in_use && strcmp(g_rate_slots[i].ip, key) == 0) {
            return &g_rate_slots[i];
        }
        if (!g_rate_slots[i].in_use && free_idx == -1) {
            free_idx = i;
        }
        if (g_rate_slots[i].in_use &&
            g_rate_slots[i].api_window_start < g_rate_slots[oldest_idx].api_window_start) {
            oldest_idx = i;
        }
    }

    int idx = (free_idx != -1) ? free_idx : oldest_idx;
    memset(&g_rate_slots[idx], 0, sizeof(RateSlot));
    snprintf(g_rate_slots[idx].ip, sizeof(g_rate_slots[idx].ip), "%s", key);
    g_rate_slots[idx].api_window_start = now;
    g_rate_slots[idx].login_window_start = now;
    g_rate_slots[idx].in_use = 1;
    return &g_rate_slots[idx];
}

int security_check_rate_limit(const char *ip, int bucket, int *retry_after) {
    time_t now = time(NULL);
    RateSlot *slot = find_or_alloc_slot(ip, now);

    if (bucket == RATE_BUCKET_LOGIN) {
        if (difftime(now, slot->login_window_start) >= 60.0) {
            slot->login_window_start = now;
            slot->login_fail_count = 0;
        }
        if (slot->login_fail_count >= LOGIN_FAIL_LIMIT_PER_MIN) {
            if (retry_after) {
                int rem = 60 - (int)difftime(now, slot->login_window_start);
                *retry_after = (rem > 0) ? rem : 1;
            }
            return 0;
        }
        return 1;
    }

    if (difftime(now, slot->api_window_start) >= 60.0) {
        slot->api_window_start = now;
        slot->api_count = 0;
    }
    slot->api_count++;
    if (slot->api_count > API_LIMIT_PER_MIN) {
        if (retry_after) {
            int rem = 60 - (int)difftime(now, slot->api_window_start);
            *retry_after = (rem > 0) ? rem : 1;
        }
        return 0;
    }
    return 1;
}

void security_record_login_failure(const char *ip) {
    time_t now = time(NULL);
    RateSlot *slot = find_or_alloc_slot(ip, now);
    if (difftime(now, slot->login_window_start) >= 60.0) {
        slot->login_window_start = now;
        slot->login_fail_count = 0;
    }
    slot->login_fail_count++;
}

void security_reset_login_failures(const char *ip) {
    time_t now = time(NULL);
    RateSlot *slot = find_or_alloc_slot(ip, now);
    slot->login_fail_count = 0;
}

void security_log_event(const char *event_type, const char *ip, const char *detail) {
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char ts[32] = "1970-01-01 00:00:00";
    if (tm_info) {
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", tm_info);
    }

    const char *safe_ip = (ip && ip[0]) ? ip : "unknown";
    const char *safe_detail = (detail && detail[0]) ? detail : "";

    fprintf(stderr, "[%s] [SECURITY] [%s] ip=%s detail=%s\n",
            ts, event_type, safe_ip, safe_detail);

    FILE *fp = fopen(SECURITY_LOG_PATH, "a");
    if (fp) {
        fprintf(fp, "[%s] [%s] ip=%s detail=%s\n", ts, event_type, safe_ip, safe_detail);
        fclose(fp);
    }
}
