
#ifndef STUDENT_LOOKUP_H
#define STUDENT_LOOKUP_H

#include <stddef.h>

/*
 * student_lookup.h
 * ----------------
 * Adapter interface for querying the authorised student information source.
 *
 * IMPORTANT ARCHITECTURAL DISTINCTION:
 *   In production, this module connects to the college's authorised student
 *   database or approved REST API (with explicit IT permission and credentials).
 *   For this academic prototype, it connects to a local SQLite simulation
 *   database containing fictional student records (database/demo_students.db).
 *   All other modules interact ONLY through these functions and structs so the
 *   data source can be swapped without changing scanning or visit-logging logic.
 */

typedef struct {
    char student_reference[32];
    char qr_token[64];
    char student_name[128];
    char admission_number[32];
    char department[64];
    char class_section[32];
    int  is_active;
} StudentRecord;

typedef enum {
    LOOKUP_OK = 0,
    LOOKUP_NOT_FOUND = 1,
    LOOKUP_INACTIVE = 2,
    LOOKUP_INVALID_INPUT = 3,
    LOOKUP_BACKEND_UNAVAILABLE = 4
} LookupStatus;

/* Initialize the student lookup adapter (demo SQLite DB path). Returns 0 on success. */
int student_lookup_init(const char *demo_db_path);

/* Cleanly close the student lookup connection. */
void student_lookup_close(void);

/* Returns 1 if the student lookup source is connected and ready, 0 otherwise. */
int student_lookup_is_available(void);

/* Look up a student by QR token (primary workflow). */
LookupStatus student_lookup_by_token(const char *token, StudentRecord *out_student);

/* Look up a student by admission number (manual fallback workflow). */
LookupStatus student_lookup_by_admission(const char *admission_number, StudentRecord *out_student);

/* Resolve a student_reference stored in library_visits back to display details. */
LookupStatus student_lookup_by_reference(const char *student_reference, StudentRecord *out_student);

/* Find student_reference IDs matching a name or admission number substring. */
int student_lookup_search_references(const char *query, char refs[][32], int max_refs);

/* List fictional students for the demo QR generator testing facility only. */
int student_lookup_list_demo_students(StudentRecord *out_list, int max_count);

/* Human-readable mode label explaining whether demo simulation or live API is active. */
const char *student_lookup_mode_name(void);

#endif /* STUDENT_LOOKUP_H */
