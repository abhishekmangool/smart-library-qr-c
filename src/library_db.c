#include "library_db.h"
#include "../vendor/sqlite3/sqlite3.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static sqlite3 *g_library_db = NULL;

static void safe_copy(char *dst, size_t dst_size, const unsigned char *src) {
    if (dst_size == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, dst_size, "%s", (const char *)src);
}

static void format_local_datetime(time_t t, char *buf, size_t buf_size) {
    struct tm *tm_info = localtime(&t);
    if (tm_info == NULL) {
        snprintf(buf, buf_size, "1970-01-01 00:00:00");
        return;
    }
    strftime(buf, buf_size, "%Y-%m-%d %H:%M:%S", tm_info);
}

static void format_local_date(time_t t, char *buf, size_t buf_size) {
    struct tm *tm_info = localtime(&t);
    if (tm_info == NULL) {
        snprintf(buf, buf_size, "1970-01-01");
        return;
    }
    strftime(buf, buf_size, "%Y-%m-%d", tm_info);
}

static int seed_demo_visits_if_empty(sqlite3 *db) {
    const char *count_sql = "SELECT COUNT(*) FROM library_visits;";
    sqlite3_stmt *stmt = NULL;
    int count = 0;

    if (sqlite3_prepare_v2(db, count_sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);

    if (count > 0) {
        return 0;
    }

    /*
     * Seed realistic fictional historical entries over the past 7 days
     * so reports and charts demonstrate real database queries out of the box.
     */
    typedef struct {
        int days_ago;
        const char *hhmmss;
        const char *student_ref;
        const char *method;
    } SeedVisit;

    static const SeedVisit seed_visits[] = {
        {6, "09:14:22", "STU-2026-001", "QR_SCAN"},
        {6, "09:45:10", "STU-2026-002", "QR_SCAN"},
        {6, "11:05:33", "STU-2026-003", "QR_SCAN"},
        {6, "14:20:08", "STU-2026-004", "QR_SCAN"},
        {5, "08:55:41", "STU-2026-001", "QR_SCAN"},
        {5, "10:12:19", "STU-2026-005", "QR_SCAN"},
        {5, "10:48:50", "STU-2026-006", "QR_SCAN"},
        {5, "13:15:27", "STU-2026-007", "MANUAL_FALLBACK"},
        {5, "15:40:12", "STU-2026-008", "QR_SCAN"},
        {4, "09:08:05", "STU-2026-002", "QR_SCAN"},
        {4, "09:30:44", "STU-2026-003", "QR_SCAN"},
        {4, "11:22:18", "STU-2026-009", "QR_SCAN"},
        {3, "08:42:11", "STU-2026-001", "QR_SCAN"},
        {3, "09:19:53", "STU-2026-004", "QR_SCAN"},
        {3, "10:55:02", "STU-2026-005", "QR_SCAN"},
        {3, "12:10:39", "STU-2026-006", "QR_SCAN"},
        {3, "14:04:28", "STU-2026-007", "QR_SCAN"},
        {3, "16:12:47", "STU-2026-002", "QR_SCAN"},
        {2, "09:05:14", "STU-2026-003", "QR_SCAN"},
        {2, "10:27:36", "STU-2026-008", "QR_SCAN"},
        {2, "13:45:09", "STU-2026-009", "QR_SCAN"},
        {2, "15:18:55", "STU-2026-001", "QR_SCAN"},
        {1, "08:50:19", "STU-2026-004", "QR_SCAN"},
        {1, "09:35:42", "STU-2026-005", "QR_SCAN"},
        {1, "11:14:07", "STU-2026-006", "QR_SCAN"},
        {1, "12:48:31", "STU-2026-002", "QR_SCAN"},
        {1, "15:02:18", "STU-2026-007", "QR_SCAN"},
        {0, "09:10:15", "STU-2026-002", "QR_SCAN"},
        {0, "09:42:51", "STU-2026-003", "QR_SCAN"}
    };

    const char *insert_sql =
        "INSERT INTO library_visits (student_reference, entry_timestamp, scan_station, entry_method) "
        "VALUES (?1, ?2, 'MAIN_DESK_01', ?3);";

    if (sqlite3_exec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL) != SQLITE_OK) {
        return -1;
    }

    if (sqlite3_prepare_v2(db, insert_sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    time_t now = time(NULL);
    size_t n = sizeof(seed_visits) / sizeof(seed_visits[0]);
    for (size_t i = 0; i < n; i++) {
        char date_buf[16];
        char ts_buf[32];
        time_t day_t = now - (time_t)seed_visits[i].days_ago * 86400;
        format_local_date(day_t, date_buf, sizeof(date_buf));
        snprintf(ts_buf, sizeof(ts_buf), "%s %s", date_buf, seed_visits[i].hhmmss);

        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_text(stmt, 1, seed_visits[i].student_ref, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 2, ts_buf, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, seed_visits[i].method, -1, SQLITE_STATIC);

        if (sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
            return -1;
        }
    }

    sqlite3_finalize(stmt);
    if (sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        return -1;
    }

    return 0;
}

int library_db_init(const char *db_path) {
    if (db_path == NULL || db_path[0] == '\0') {
        return -1;
    }

    if (g_library_db != NULL) {
        sqlite3_close(g_library_db);
        g_library_db = NULL;
    }

    if (sqlite3_open(db_path, &g_library_db) != SQLITE_OK) {
        fprintf(stderr, "[library_db] Failed to open %s: %s\n",
                db_path,
                g_library_db ? sqlite3_errmsg(g_library_db) : "out of memory");
        if (g_library_db) {
            sqlite3_close(g_library_db);
            g_library_db = NULL;
        }
        return -1;
    }

    sqlite3_busy_timeout(g_library_db, 3000);

    const char *schema_sql =
        "CREATE TABLE IF NOT EXISTS library_visits ("
        "    visit_id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "    student_reference TEXT NOT NULL,"
        "    entry_timestamp   TEXT NOT NULL,"
        "    scan_station      TEXT NOT NULL DEFAULT 'MAIN_DESK_01',"
        "    entry_method      TEXT NOT NULL DEFAULT 'QR_SCAN'"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_visits_timestamp   ON library_visits(entry_timestamp DESC);"
        "CREATE INDEX IF NOT EXISTS idx_visits_student_ref ON library_visits(student_reference);";

    char *err_msg = NULL;
    if (sqlite3_exec(g_library_db, schema_sql, NULL, NULL, &err_msg) != SQLITE_OK) {
        fprintf(stderr, "[library_db] Schema error: %s\n", err_msg ? err_msg : "unknown");
        sqlite3_free(err_msg);
        library_db_close();
        return -1;
    }

    if (seed_demo_visits_if_empty(g_library_db) != 0) {
        fprintf(stderr, "[library_db] Warning: failed to seed demo visit history.\n");
    }

    return 0;
}

void library_db_close(void) {
    if (g_library_db != NULL) {
        sqlite3_close(g_library_db);
        g_library_db = NULL;
    }
}

int library_db_is_available(void) {
    return g_library_db != NULL ? 1 : 0;
}

int library_db_record_visit(const char *student_reference,
                            const char *scan_station,
                            const char *entry_method,
                            VisitRecord *out_visit,
                            char *err_buf,
                            size_t err_size) {
    if (g_library_db == NULL) {
        if (err_buf && err_size > 0) {
            snprintf(err_buf, err_size, "Library visit database is unavailable.");
        }
        return -1;
    }

    if (student_reference == NULL || student_reference[0] == '\0') {
        if (err_buf && err_size > 0) {
            snprintf(err_buf, err_size, "Missing student_reference for visit record.");
        }
        return -1;
    }

    const char *station = (scan_station && scan_station[0]) ? scan_station : "MAIN_DESK_01";
    const char *method  = (entry_method && entry_method[0]) ? entry_method : "QR_SCAN";

    char ts_buf[32];
    format_local_datetime(time(NULL), ts_buf, sizeof(ts_buf));

    const char *sql =
        "INSERT INTO library_visits (student_reference, entry_timestamp, scan_station, entry_method) "
        "VALUES (?1, ?2, ?3, ?4);";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_library_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        if (err_buf && err_size > 0) {
            snprintf(err_buf, err_size, "SQLite prepare failed: %s", sqlite3_errmsg(g_library_db));
        }
        return -1;
    }

    sqlite3_bind_text(stmt, 1, student_reference, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ts_buf, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, station, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, method, -1, SQLITE_TRANSIENT);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        if (err_buf && err_size > 0) {
            snprintf(err_buf, err_size, "SQLite insert failed: %s", sqlite3_errmsg(g_library_db));
        }
        return -1;
    }

    if (out_visit != NULL) {
        memset(out_visit, 0, sizeof(*out_visit));
        out_visit->visit_id = (int)sqlite3_last_insert_rowid(g_library_db);
        snprintf(out_visit->student_reference, sizeof(out_visit->student_reference), "%s", student_reference);
        snprintf(out_visit->entry_timestamp, sizeof(out_visit->entry_timestamp), "%s", ts_buf);
        snprintf(out_visit->scan_station, sizeof(out_visit->scan_station), "%s", station);
        snprintf(out_visit->entry_method, sizeof(out_visit->entry_method), "%s", method);
    }

    return 0;
}

static int ref_matches_list(const char *ref, const char (*list)[32], int count) {
    for (int i = 0; i < count; i++) {
        if (strcmp(ref, list[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

int library_db_query_visits(const char *date_filter,
                            const char (*matching_refs)[32],
                            int num_matching_refs,
                            int filter_by_refs,
                            int limit,
                            VisitRecord *out_visits,
                            int max_visits) {
    if (g_library_db == NULL || out_visits == NULL || max_visits <= 0) {
        return -1;
    }

    if (filter_by_refs && num_matching_refs == 0) {
        return 0;
    }

    int effective_limit = (limit > 0 && limit < max_visits) ? limit : max_visits;
    const char *date_param = (date_filter != NULL) ? date_filter : "";

    /* Fetch a larger window when post-filtering by student references in C */
    int sql_limit = filter_by_refs ? 1000 : effective_limit;

    const char *sql =
        "SELECT visit_id, student_reference, entry_timestamp, scan_station, entry_method "
        "FROM library_visits "
        "WHERE (?1 = '' OR substr(entry_timestamp, 1, 10) = ?1) "
        "ORDER BY entry_timestamp DESC, visit_id DESC "
        "LIMIT ?2;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_library_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_text(stmt, 1, date_param, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, sql_limit);

    int count = 0;
    while (count < effective_limit && sqlite3_step(stmt) == SQLITE_ROW) {
        VisitRecord rec;
        memset(&rec, 0, sizeof(rec));
        rec.visit_id = sqlite3_column_int(stmt, 0);
        safe_copy(rec.student_reference, sizeof(rec.student_reference), sqlite3_column_text(stmt, 1));
        safe_copy(rec.entry_timestamp,   sizeof(rec.entry_timestamp),   sqlite3_column_text(stmt, 2));
        safe_copy(rec.scan_station,      sizeof(rec.scan_station),      sqlite3_column_text(stmt, 3));
        safe_copy(rec.entry_method,      sizeof(rec.entry_method),      sqlite3_column_text(stmt, 4));

        if (filter_by_refs && !ref_matches_list(rec.student_reference, matching_refs, num_matching_refs)) {
            continue;
        }

        out_visits[count++] = rec;
    }

    sqlite3_finalize(stmt);
    return count;
}

int library_db_get_today_counts(int *out_total_today, int *out_unique_today) {
    if (g_library_db == NULL || out_total_today == NULL || out_unique_today == NULL) {
        return -1;
    }

    char today_str[16];
    format_local_date(time(NULL), today_str, sizeof(today_str));

    const char *sql =
        "SELECT COUNT(*), COUNT(DISTINCT student_reference) "
        "FROM library_visits "
        "WHERE substr(entry_timestamp, 1, 10) = ?1;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_library_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_text(stmt, 1, today_str, -1, SQLITE_TRANSIENT);

    *out_total_today = 0;
    *out_unique_today = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        *out_total_today  = sqlite3_column_int(stmt, 0);
        *out_unique_today = sqlite3_column_int(stmt, 1);
    }

    sqlite3_finalize(stmt);
    return 0;
}

int library_db_get_daily_stats(int days, DailyStat *out_stats, int max_days) {
    if (g_library_db == NULL || out_stats == NULL || days <= 0 || max_days <= 0) {
        return -1;
    }

    int count = (days < max_days) ? days : max_days;
    const char *sql =
        "SELECT COUNT(*), COUNT(DISTINCT student_reference) "
        "FROM library_visits "
        "WHERE substr(entry_timestamp, 1, 10) = ?1;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_library_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }

    time_t now = time(NULL);
    for (int i = 0; i < count; i++) {
        int days_ago = (count - 1) - i;
        time_t day_t = now - (time_t)days_ago * 86400;

        memset(&out_stats[i], 0, sizeof(out_stats[i]));
        format_local_date(day_t, out_stats[i].date_str, sizeof(out_stats[i].date_str));

        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_text(stmt, 1, out_stats[i].date_str, -1, SQLITE_TRANSIENT);

        if (sqlite3_step(stmt) == SQLITE_ROW) {
            out_stats[i].total_entries   = sqlite3_column_int(stmt, 0);
            out_stats[i].unique_students = sqlite3_column_int(stmt, 1);
        }
    }

    sqlite3_finalize(stmt);
    return count;
}
