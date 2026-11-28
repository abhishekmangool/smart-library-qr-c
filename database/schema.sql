-- ============================================================================
-- QR-Based Smart Library Entry Management System
-- Database Schema Reference
-- ============================================================================
-- Architecture Note:
--   1. demo_students.db simulates the college's authorised student database
--      for this academic demonstration. In production, student_lookup.c/.h
--      would query the college's approved API or central database instead.
--   2. library_visits.db stores only the library's visit records using a
--      student_reference key, avoiding duplication of personal details.
-- ============================================================================

-- [1] Simulated College Student Directory (database/demo_students.db)
CREATE TABLE IF NOT EXISTS college_students (
    student_reference TEXT PRIMARY KEY,
    qr_token          TEXT NOT NULL UNIQUE,
    student_name      TEXT NOT NULL,
    admission_number  TEXT NOT NULL UNIQUE,
    department        TEXT NOT NULL,
    class_section     TEXT NOT NULL,
    is_active         INTEGER NOT NULL DEFAULT 1
);

CREATE INDEX IF NOT EXISTS idx_students_token ON college_students(qr_token);
CREATE INDEX IF NOT EXISTS idx_students_adm   ON college_students(admission_number);

-- [2] Library Visit Log Database (database/library_visits.db)
CREATE TABLE IF NOT EXISTS library_visits (
    visit_id          INTEGER PRIMARY KEY AUTOINCREMENT,
    student_reference TEXT NOT NULL,
    entry_timestamp   TEXT NOT NULL,
    scan_station      TEXT NOT NULL DEFAULT 'MAIN_DESK_01',
    entry_method      TEXT NOT NULL DEFAULT 'QR_SCAN'
);

CREATE INDEX IF NOT EXISTS idx_visits_timestamp   ON library_visits(entry_timestamp DESC);
CREATE INDEX IF NOT EXISTS idx_visits_student_ref ON library_visits(student_reference);
