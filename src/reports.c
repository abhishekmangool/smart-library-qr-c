#include "reports.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static void enrich_visit(const VisitRecord *visit, EnrichedVisit *out) {
    memset(out, 0, sizeof(*out));
    out->visit_id = visit->visit_id;
    snprintf(out->student_reference, sizeof(out->student_reference), "%s", visit->student_reference);
    snprintf(out->entry_timestamp,   sizeof(out->entry_timestamp),   "%s", visit->entry_timestamp);
    snprintf(out->scan_station,      sizeof(out->scan_station),      "%s", visit->scan_station);
    snprintf(out->entry_method,      sizeof(out->entry_method),      "%s", visit->entry_method);

    StudentRecord student;
    LookupStatus st = student_lookup_by_reference(visit->student_reference, &student);
    if (st == LOOKUP_OK || st == LOOKUP_INACTIVE) {
        snprintf(out->student_name,     sizeof(out->student_name),     "%s", student.student_name);
        snprintf(out->admission_number, sizeof(out->admission_number), "%s", student.admission_number);
        snprintf(out->department,       sizeof(out->department),       "%s", student.department);
        snprintf(out->class_section,    sizeof(out->class_section),    "%s", student.class_section);
    } else {
        snprintf(out->student_name,     sizeof(out->student_name),     "Unknown Record");
        snprintf(out->admission_number, sizeof(out->admission_number), "%s", visit->student_reference);
        snprintf(out->department,       sizeof(out->department),       "Unavailable");
        snprintf(out->class_section,    sizeof(out->class_section),    "-");
    }
}

int reports_get_entries(const char *search_query,
                        const char *date_filter,
                        int limit,
                        EnrichedVisit *out_entries,
                        int max_entries) {
    if (out_entries == NULL || max_entries <= 0) {
        return -1;
    }

    char matching_refs[64][32];
    int num_matching_refs = 0;
    int filter_by_refs = 0;

    if (search_query != NULL && search_query[0] != '\0') {
        filter_by_refs = 1;
        num_matching_refs = student_lookup_search_references(search_query, matching_refs, 64);
        if (num_matching_refs < 0) {
            return -1;
        }
        if (num_matching_refs == 0) {
            return 0;
        }
    }

    VisitRecord visits[256];
    int cap = (max_entries < 256) ? max_entries : 256;
    int req_limit = (limit > 0 && limit < cap) ? limit : cap;

    int count = library_db_query_visits(date_filter,
                                        matching_refs,
                                        num_matching_refs,
                                        filter_by_refs,
                                        req_limit,
                                        visits,
                                        cap);
    if (count < 0) {
        return -1;
    }

    for (int i = 0; i < count; i++) {
        enrich_visit(&visits[i], &out_entries[i]);
    }

    return count;
}

int reports_get_department_breakdown(int days,
                                     DepartmentStat *out_depts,
                                     int max_depts) {
    if (out_depts == NULL || max_depts <= 0 || days <= 0) {
        return -1;
    }

    VisitRecord visits[512];
    int count = library_db_query_visits("", NULL, 0, 0, 512, visits, 512);
    if (count < 0) {
        return -1;
    }

    /* Compute cutoff date string YYYY-MM-DD for (today - (days - 1)) */
    time_t cutoff_t = time(NULL) - (time_t)(days - 1) * 86400;
    struct tm *tm_info = localtime(&cutoff_t);
    char cutoff_date[16] = "1970-01-01";
    if (tm_info != NULL) {
        strftime(cutoff_date, sizeof(cutoff_date), "%Y-%m-%d", tm_info);
    }

    int num_depts = 0;
    for (int i = 0; i < count; i++) {
        if (strncmp(visits[i].entry_timestamp, cutoff_date, 10) < 0) {
            continue;
        }

        StudentRecord student;
        LookupStatus st = student_lookup_by_reference(visits[i].student_reference, &student);
        const char *dept_name = (st == LOOKUP_OK || st == LOOKUP_INACTIVE)
                                    ? student.department
                                    : "Other / Unknown";

        int found_idx = -1;
        for (int d = 0; d < num_depts; d++) {
            if (strcmp(out_depts[d].department, dept_name) == 0) {
                found_idx = d;
                break;
            }
        }

        if (found_idx != -1) {
            out_depts[found_idx].count++;
        } else if (num_depts < max_depts) {
            snprintf(out_depts[num_depts].department,
                     sizeof(out_depts[num_depts].department),
                     "%s", dept_name);
            out_depts[num_depts].count = 1;
            num_depts++;
        }
    }

    /* Sort descending by count (simple insertion sort) */
    for (int i = 1; i < num_depts; i++) {
        DepartmentStat key = out_depts[i];
        int j = i - 1;
        while (j >= 0 && out_depts[j].count < key.count) {
            out_depts[j + 1] = out_depts[j];
            j--;
        }
        out_depts[j + 1] = key;
    }

    return num_depts;
}
