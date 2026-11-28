-- ============================================================================
-- Fictional Demonstration Student Records (Academic Prototype Only)
-- NOT connected to any real college or SCMS database.
-- Each QR code stores ONLY the qr_token (never personal student details).
-- ============================================================================

INSERT OR IGNORE INTO college_students
    (student_reference, qr_token, student_name, admission_number, department, class_section, is_active)
VALUES
    ('STU-2026-001', 'LIB-7F3A92K', 'Aarav Nair',        'ADM2026001', 'Computer Science & Engg.', 'S2 CSE-A', 1),
    ('STU-2026-002', 'LIB-4D8C15M', 'Meera Krishnan',    'ADM2026002', 'Computer Science & Engg.', 'S2 CSE-A', 1),
    ('STU-2026-003', 'LIB-9B2E64P', 'Rohan Varghese',    'ADM2026003', 'Electronics & Comm.',      'S4 ECE-B', 1),
    ('STU-2026-004', 'LIB-3K7H51W', 'Ananya Menon',      'ADM2026004', 'Artificial Intelligence',  'S2 AI-A',  1),
    ('STU-2026-005', 'LIB-6T1P88R', 'Devika Suresh',     'ADM2026005', 'Mechanical Engineering',   'S6 ME-A',  1),
    ('STU-2026-006', 'LIB-2N5Q39X', 'Karthik Pillai',    'ADM2026006', 'Computer Science & Engg.', 'S4 CSE-B', 1),
    ('STU-2026-007', 'LIB-8M4V72J', 'Sneha George',      'ADM2026007', 'Civil Engineering',        'S6 CE-A',  1),
    ('STU-2026-008', 'LIB-5W9L43Z', 'Vishnu Prasad',     'ADM2026008', 'Electrical & Electronics', 'S4 EEE-A', 1),
    ('STU-2026-009', 'LIB-1X6R20D', 'Nandini Thomas',    'ADM2026009', 'Information Technology',   'S2 IT-A',  1),
    ('STU-2026-010', 'LIB-INACT04', 'Arjun Mathew',      'ADM2025099', 'Computer Science & Engg.', 'S8 CSE-A', 0);
