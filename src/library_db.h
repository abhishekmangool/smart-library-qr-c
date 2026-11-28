#ifndef LIBRARY_DB_H
#define LIBRARY_DB_H

#include <stddef.h>

/*
 * library_db.h
 * ------------
 * Manages the library's SQLite visit database (database/library_visits.db).
 * Stores visit_id, student_reference, entry_timestamp, scan_station, and
 * entry_method using prepared SQL statements without duplicating student PII.
 */

typedef struct {
    int  visit_id;
    char student_reference[32];
    char entry_timestamp[32]; /* Format: YYYY-MM-DD HH:MM:SS (local time) */
    char scan_station[32];
    char entry_method[24];    /* "QR_SCAN" or "MANUAL_FALLBACK" */
} VisitRecord;

typedef struct {
    char date_str[16];        /* Format: YYYY-MM-DD */
    int  total_entries;
    int  unique_students;
} DailyStat;

/* Initialize library_visits.db, create table/indexes, and seed demo history if empty. */
int library_db_init(const char *db_path);

/* Close the library SQLite database cleanly. */
void library_db_close(void);

/* Returns 1 if the library visit database is connected, 0 otherwise. */
int library_db_is_available(void);

/*
 * Record a single library entry using a prepared INSERT statement.
 * Returns 0 on success (populating out_visit) or -1 on SQL/DB error.
 */
int library_db_record_visit(const char *student_reference,
                            const char *scan_station,
                            const char *entry_method,
                            VisitRecord *out_visit,
                            char *err_buf,
                            size_t err_size);

/*
 * Query visit records ordered newest-first.
 * - date_filter: optional "YYYY-MM-DD" string (NULL or "" for all dates)
 * - filter_by_refs: if non-zero, restricts results to matching_refs[0..num_refs-1]
 * Returns number of records written to out_visits, or -1 on DB error.
 */
int library_db_query_visits(const char *date_filter,
                            const char (*matching_refs)[32],
                            int num_matching_refs,
                            int filter_by_refs,
                            int limit,
                            VisitRecord *out_visits,
                            int max_visits);

/* Fetch total entries and unique students for the current local date. */
int library_db_get_today_counts(int *out_total_today, int *out_unique_today);

/* Fetch daily visitor counts for the last `days` calendar days (oldest to newest). */
int library_db_get_daily_stats(int days, DailyStat *out_stats, int max_days);

#endif /* LIBRARY_DB_H */
