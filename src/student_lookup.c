#include "student_lookup.h"
#include "../vendor/sqlite3/sqlite3.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/*
 * Simulated college student database connection.
 * In a real deployment, this static handle would be replaced with an
 * authorised college API client or central DB connection pool.
 */
static sqlite3 *g_student_db = NULL;

static void safe_copy(char *dst, size_t dst_size, const unsigned char *src) {
    if (dst_size == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, dst_size, "%s", (const char *)src);
}

static void populate_student_from_stmt(sqlite3_stmt *stmt, StudentRecord *out) {
    memset(out, 0, sizeof(*out));
    safe_copy(out->student_reference, sizeof(out->student_reference), sqlite3_column_text(stmt, 0));
    safe_copy(out->qr_token,          sizeof(out->qr_token),          sqlite3_column_text(stmt, 1));
    safe_copy(out->student_name,      sizeof(out->student_name),      sqlite3_column_text(stmt, 2));
    safe_copy(out->admission_number,  sizeof(out->admission_number),  sqlite3_column_text(stmt, 3));
    safe_copy(out->department,        sizeof(out->department),        sqlite3_column_text(stmt, 4));
    safe_copy(out->class_section,     sizeof(out->class_section),     sqlite3_column_text(stmt, 5));
    out->is_active = sqlite3_column_int(stmt, 6);
}

static int seed_demo_students_if_empty(sqlite3 *db) {
    const char *count_sql = "SELECT COUNT(*) FROM college_students;";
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

    typedef struct {
        const char *ref;
        const char *token;
        const char *name;
        const char *adm;
        const char *dept;
        const char *cls;
        int active;
    } DemoSeedRow;

    static const DemoSeedRow rows[] = {
        {"STU-2026-001", "LIB-7F3A92K", "Aarav Nair",     "ADM2026001", "Computer Science & Engg.", "S2 CSE-A", 1},
        {"STU-2026-002", "LIB-4D8C15M", "Meera Krishnan", "ADM2026002", "Computer Science & Engg.", "S2 CSE-A", 1},
        {"STU-2026-003", "LIB-9B2E64P", "Rohan Varghese", "ADM2026003", "Electronics & Comm.",      "S4 ECE-B", 1},
        {"STU-2026-004", "LIB-3K7H51W", "Ananya Menon",   "ADM2026004", "Artificial Intelligence",  "S2 AI-A",  1},
        {"STU-2026-005", "LIB-6T1P88R", "Devika Suresh",  "ADM2026005", "Mechanical Engineering",   "S6 ME-A",  1},
        {"STU-2026-006", "LIB-2N5Q39X", "Karthik Pillai", "ADM2026006", "Computer Science & Engg.", "S4 CSE-B", 1},
        {"STU-2026-007", "LIB-8M4V72J", "Sneha George",   "ADM2026007", "Civil Engineering",        "S6 CE-A",  1},
        {"STU-2026-008", "LIB-5W9L43Z", "Vishnu Prasad",  "ADM2026008", "Electrical & Electronics", "S4 EEE-A", 1},
        {"STU-2026-009", "LIB-1X6R20D", "Nandini Thomas", "ADM2026009", "Information Technology",   "S2 IT-A",  1},
        {"STU-2026-010", "LIB-INACT04", "Arjun Mathew",   "ADM2025099", "Computer Science & Engg.", "S8 CSE-A", 0}
    };

    const char *insert_sql =
        "INSERT INTO college_students "
        "(student_reference, qr_token, student_name, admission_number, department, class_section, is_active) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);";

    if (sqlite3_exec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL) != SQLITE_OK) {
        return -1;
    }

    if (sqlite3_prepare_v2(db, insert_sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    size_t num_rows = sizeof(rows) / sizeof(rows[0]);
    for (size_t i = 0; i < num_rows; i++) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        sqlite3_bind_text(stmt, 1, rows[i].ref,   -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 2, rows[i].token, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 3, rows[i].name,  -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 4, rows[i].adm,   -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 5, rows[i].dept,  -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 6, rows[i].cls,   -1, SQLITE_STATIC);
        sqlite3_bind_int(stmt, 7, rows[i].active);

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

int student_lookup_init(const char *demo_db_path) {
    if (demo_db_path == NULL || demo_db_path[0] == '\0') {
        return -1;
    }

    if (g_student_db != NULL) {
        sqlite3_close(g_student_db);
        g_student_db = NULL;
    }

    if (sqlite3_open(demo_db_path, &g_student_db) != SQLITE_OK) {
        fprintf(stderr, "[student_lookup] Failed to open %s: %s\n",
                demo_db_path,
                g_student_db ? sqlite3_errmsg(g_student_db) : "out of memory");
        if (g_student_db) {
            sqlite3_close(g_student_db);
            g_student_db = NULL;
        }
        return -1;
    }

    sqlite3_busy_timeout(g_student_db, 3000);

    const char *schema_sql =
        "CREATE TABLE IF NOT EXISTS college_students ("
        "    student_reference TEXT PRIMARY KEY,"
        "    qr_token          TEXT NOT NULL UNIQUE,"
        "    student_name      TEXT NOT NULL,"
        "    admission_number  TEXT NOT NULL UNIQUE,"
        "    department        TEXT NOT NULL,"
        "    class_section     TEXT NOT NULL,"
        "    is_active         INTEGER NOT NULL DEFAULT 1"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_students_token ON college_students(qr_token);"
        "CREATE INDEX IF NOT EXISTS idx_students_adm   ON college_students(admission_number);";

    char *err_msg = NULL;
    if (sqlite3_exec(g_student_db, schema_sql, NULL, NULL, &err_msg) != SQLITE_OK) {
        fprintf(stderr, "[student_lookup] Schema error: %s\n", err_msg ? err_msg : "unknown");
        sqlite3_free(err_msg);
        student_lookup_close();
        return -1;
    }

    if (seed_demo_students_if_empty(g_student_db) != 0) {
        fprintf(stderr, "[student_lookup] Failed to seed fictional demo student records.\n");
        student_lookup_close();
        return -1;
    }

    return 0;
}

void student_lookup_close(void) {
    if (g_student_db != NULL) {
        sqlite3_close(g_student_db);
        g_student_db = NULL;
    }
}

int student_lookup_is_available(void) {
    return g_student_db != NULL ? 1 : 0;
}

static LookupStatus lookup_single_by_sql(const char *sql, const char *param, StudentRecord *out_student) {
    if (g_student_db == NULL) {
        return LOOKUP_BACKEND_UNAVAILABLE;
    }
    if (param == NULL || param[0] == '\0' || out_student == NULL) {
        return LOOKUP_INVALID_INPUT;
    }

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_student_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LOOKUP_BACKEND_UNAVAILABLE;
    }

    sqlite3_bind_text(stmt, 1, param, -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        populate_student_from_stmt(stmt, out_student);
        sqlite3_finalize(stmt);
        if (!out_student->is_active) {
            return LOOKUP_INACTIVE;
        }
        return LOOKUP_OK;
    }

    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        return LOOKUP_NOT_FOUND;
    }
    return LOOKUP_BACKEND_UNAVAILABLE;
}

LookupStatus student_lookup_by_token(const char *token, StudentRecord *out_student) {
    const char *sql =
        "SELECT student_reference, qr_token, student_name, admission_number, "
        "       department, class_section, is_active "
        "FROM college_students "
        "WHERE UPPER(qr_token) = UPPER(?1) LIMIT 1;";
    return lookup_single_by_sql(sql, token, out_student);
}

LookupStatus student_lookup_by_admission(const char *admission_number, StudentRecord *out_student) {
    const char *sql =
        "SELECT student_reference, qr_token, student_name, admission_number, "
        "       department, class_section, is_active "
        "FROM college_students "
        "WHERE UPPER(admission_number) = UPPER(?1) LIMIT 1;";
    return lookup_single_by_sql(sql, admission_number, out_student);
}

LookupStatus student_lookup_by_reference(const char *student_reference, StudentRecord *out_student) {
    const char *sql =
        "SELECT student_reference, qr_token, student_name, admission_number, "
        "       department, class_section, is_active "
        "FROM college_students "
        "WHERE student_reference = ?1 LIMIT 1;";
    return lookup_single_by_sql(sql, student_reference, out_student);
}

int student_lookup_search_references(const char *query, char refs[][32], int max_refs) {
    if (g_student_db == NULL || query == NULL || max_refs <= 0) {
        return -1;
    }

    char like_pattern[160];
    snprintf(like_pattern, sizeof(like_pattern), "%%%s%%", query);

    const char *sql =
        "SELECT student_reference "
        "FROM college_students "
        "WHERE student_name LIKE ?1 COLLATE NOCASE "
        "   OR admission_number LIKE ?1 COLLATE NOCASE "
        "LIMIT ?2;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_student_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_text(stmt, 1, like_pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, max_refs);

    int count = 0;
    while (count < max_refs && sqlite3_step(stmt) == SQLITE_ROW) {
        safe_copy(refs[count], 32, sqlite3_column_text(stmt, 0));
        count++;
    }

    sqlite3_finalize(stmt);
    return count;
}

int student_lookup_list_demo_students(StudentRecord *out_list, int max_count) {
    if (g_student_db == NULL || out_list == NULL || max_count <= 0) {
        return -1;
    }

    const char *sql =
        "SELECT student_reference, qr_token, student_name, admission_number, "
        "       department, class_section, is_active "
        "FROM college_students "
        "ORDER BY is_active DESC, admission_number ASC "
        "LIMIT ?1;";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_student_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_int(stmt, 1, max_count);

    int count = 0;
    while (count < max_count && sqlite3_step(stmt) == SQLITE_ROW) {
        populate_student_from_stmt(stmt, &out_list[count]);
        count++;
    }

    sqlite3_finalize(stmt);
    return count;
}

const char *student_lookup_mode_name(void) {
    return "DEMO_LOCAL_SQLITE (Simulated Fictional College DB)";
}
