#ifndef REPORTS_H
#define REPORTS_H

#include "library_db.h"
#include "student_lookup.h"

/*
 * reports.h
 * ---------
 * Combines library visit records from library_db with student display fields
 * from student_lookup to produce dashboard summaries, searchable history,
 * and 7-day visitor analytics.
 */

typedef struct {
    int  visit_id;
    char student_reference[32];
    char student_name[128];
    char admission_number[32];
    char department[64];
    char class_section[32];
    char entry_timestamp[32];
    char scan_station[32];
    char entry_method[24];
} EnrichedVisit;

typedef struct {
    char department[64];
    int  count;
} DepartmentStat;

/*
 * Fetch enriched visit history (newest first).
 * Supports optional text search (name or admission number) and YYYY-MM-DD date filter.
 * Returns number of entries populated, or -1 on error.
 */
int reports_get_entries(const char *search_query,
                        const char *date_filter,
                        int limit,
                        EnrichedVisit *out_entries,
                        int max_entries);

/*
 * Compute department-wise entry counts over the last `days` days (e.g., 7 days).
 * Returns number of unique departments populated, or -1 on error.
 */
int reports_get_department_breakdown(int days,
                                     DepartmentStat *out_depts,
                                     int max_depts);

#endif /* REPORTS_H */
