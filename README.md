# QR-Based Smart Library Entry Management System

A full-stack C + SQLite + Web Dashboard prototype designed to replace manual paper library logbooks in colleges.

> **Important Academic Prototype Notice:**
> In the intended real-world college deployment, the student lookup module connects to the college's **authorised student database or approved API** (with explicit IT permission). Because live college/SCMS database access is not available for this academic demonstration, this prototype simulates the college directory using **fictional student records** stored in a local SQLite file (`database/demo_students.db`). This demo database is **not** connected to any real college or SCMS system.

---

## 1. Project Overview

### How the Real-World System Works
1. Every registered student has a unique QR code printed on the **backside of their physical college ID card**.
2. The QR code contains **only a unique identification token** (for example, `LIB-7F3A92K`) — **never** personal information such as name, admission number, department, or phone number.
3. A fixed webcam is mounted at the library administrator's desk.
4. When a student enters, they hold the back of their ID card in front of the desk camera (no student phone app, website, or login is needed).
5. The dashboard decodes the token and sends it to the **C backend** over HTTP.
6. The C backend validates the token format, checks for duplicate scans within a configurable cooldown (15 seconds), queries the **Student Lookup module**, and records the visit in the **Library SQLite database** with a timestamp.

---

## 2. Folder Structure

```text
library project using c/
├── src/
│   ├── main.c                  # Program startup, DB initialization, graceful shutdown
│   ├── server.h / server.c     # Winsock2 HTTP/1.1 server, static file server, REST API & auth
│   ├── qr_scanner.h / .c       # Token validation, sanitization, and duplicate-scan cooldown
│   ├── student_lookup.h / .c   # Decoupled college student lookup adapter (demo SQLite DB)
│   ├── library_db.h / .c       # Library visit SQLite DB using prepared SQL statements
│   ├── reports.h / .c          # Searchable history, daily stats, and 7-day breakdown
│   └── mingw_sqlite_compat.h   # MinGW header compatibility helper for SQLite3
├── vendor/
│   └── sqlite3/
│       ├── sqlite3.c           # Official SQLite3 C amalgamation (compiled statically)
│       └── sqlite3.h
├── database/
│   ├── schema.sql              # Reference SQL schema for both databases
│   ├── seed_demo.sql           # Reference fictional student seed records
│   ├── demo_students.db        # Auto-created on first run (fictional student directory)
│   └── library_visits.db       # Auto-created on first run (visit logs only, no PII)
├── frontend/
│   ├── index.html              # Administrator login & dashboard UI
│   ├── css/styles.css          # Responsive dashboard styling
│   ├── js/
│   │   ├── api.js              # Fetch wrapper & session token handling
│   │   ├── scanner.js          # Webcam capture (getUserMedia) + jsQR frame decoding
│   │   ├── reports.js          # SVG 7-day usage chart & department breakdown
│   │   └── app.js              # UI controller, manual fallback, history, demo QR modal
│   └── vendor/
│       ├── jsQR.js             # Local offline QR code decoder library
│       └── qrcode.min.js       # Local offline QR generator (Demo Test QR modal only)
├── Makefile                    # Build rules for mingw32-make
├── build.bat                   # One-click Windows build script
└── README.md                   # This documentation file
```

---

## 3. Technologies & Libraries Used

| Layer | Technology | Purpose |
| :--- | :--- | :--- |
| **Backend Language** | C (C99, MinGW GCC 6.3.0) | Core business logic, HTTP server, validation, SQL access |
| **Networking** | Windows Winsock2 (`ws2_32`) | Lightweight HTTP/1.1 server serving UI and JSON APIs |
| **Database** | SQLite3 C Amalgamation | Embedded SQL database using prepared statements (`sqlite3_prepare_v2`) |
| **Frontend** | HTML5, CSS3, Vanilla JavaScript | Responsive administrator-only dashboard |
| **Webcam & QR Decode** | Browser `getUserMedia` + `jsQR` | Live webcam frame capture and QR token extraction |
| **Test QR Generator** | `qrcode.min.js` | Generates fictional test QR codes inside the Demo Testing modal |

All third-party libraries (`sqlite3`, `jsQR`, `qrcode.min.js`) are already vendored inside the project folder, so **no internet connection or external DLLs are required** at runtime.

---

## 4. Installation & Build Instructions (Windows)

### Prerequisites
- Windows 10/11 with **MinGW GCC** installed (verified with `C:\MinGW\bin\gcc.exe`, GCC 6.3.0) and `C:\MinGW\bin` in your system `PATH`.
- A modern web browser (Google Chrome, Microsoft Edge, Brave, or Firefox).
- A laptop webcam or USB webcam (optional: a manual admission-number fallback and a simulator button in the Demo QR modal are included if no camera is attached).

### Exact Commands to Compile the C Backend

Open PowerShell or Command Prompt in the project directory (`c:\Users\swaga\Downloads\library project using c`) and run either:

**Option A — Using `mingw32-make`:**
```powershell
mingw32-make
```

**Option B — Using `build.bat`:**
```cmd
build.bat
```

Both produce `library_server.exe` in the project root. To clean object files and rebuild from scratch:
```powershell
mingw32-make clean
mingw32-make
```

---

## 5. How to Start the Website

1. Run the compiled C backend server from the project root:
   ```powershell
   .\library_server.exe
   ```
   *(Optional: pass a custom port, e.g., `.\library_server.exe 9090`. Default port is `8080`.)*

2. You should see output similar to:
   ```text
   ============================================================
     QR-Based Smart Library Entry Management System (C Backend)
   ============================================================
   [main] QR cooldown suppression: 15 seconds
   [main] Student lookup source: DEMO_LOCAL_SQLITE (Simulated Fictional College DB)
   [main] Library visits SQLite DB: database/library_visits.db
   [server] Smart Library C Backend running at http://localhost:8080
   ```

3. Open your browser and navigate to:
   ```text
   http://localhost:8080
   ```
   *(Important: use `http://localhost:8080`, not `file://`, because browsers only allow webcam access on `localhost` or `https://`.)*

---

## 6. Demo Login Credentials

Use these clearly documented demonstration credentials on the login screen:
- **Username:** `admin`
- **Password:** `library2026`

*(There is also an **Auto-fill** button on the login card for quick viva demonstrations.)*

---

## 7. Sample QR Tokens & Fictional Student Records

On first run, `student_lookup.c` creates `database/demo_students.db` and seeds 10 fictional records. Each QR code encodes **only the `qr_token` string**.

| Student Ref | QR Token (Encoded in QR) | Student Name | Admission No. | Department | Class / Section | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `STU-2026-001` | `LIB-7F3A92K` | Aarav Nair | `ADM2026001` | Computer Science & Engg. | `S2 CSE-A` | Active |
| `STU-2026-002` | `LIB-4D8C15M` | Meera Krishnan | `ADM2026002` | Computer Science & Engg. | `S2 CSE-A` | Active |
| `STU-2026-003` | `LIB-9B2E64P` | Rohan Varghese | `ADM2026003` | Electronics & Comm. | `S4 ECE-B` | Active |
| `STU-2026-004` | `LIB-3K7H51W` | Ananya Menon | `ADM2026004` | Artificial Intelligence | `S2 AI-A` | Active |
| `STU-2026-005` | `LIB-6T1P88R` | Devika Suresh | `ADM2026005` | Mechanical Engineering | `S6 ME-A` | Active |
| `STU-2026-006` | `LIB-2N5Q39X` | Karthik Pillai | `ADM2026006` | Computer Science & Engg. | `S4 CSE-B` | Active |
| `STU-2026-007` | `LIB-8M4V72J` | Sneha George | `ADM2026007` | Civil Engineering | `S6 CE-A` | Active |
| `STU-2026-008` | `LIB-5W9L43Z` | Vishnu Prasad | `ADM2026008` | Electrical & Electronics | `S4 EEE-A` | Active |
| `STU-2026-009` | `LIB-1X6R20D` | Nandini Thomas | `ADM2026009` | Information Technology | `S2 IT-A` | Active |
| `STU-2026-010` | `LIB-INACT04` | Arjun Mathew | `ADM2025099` | Computer Science & Engg. | `S8 CSE-A` | **Inactive** |

---

## 8. How to Test Every Workflow & Edge Case

### A. Testing Live Webcam QR Scanning
1. Sign in to the dashboard (`admin` / `library2026`).
2. Click **Demo Test QR Cards** in the left sidebar (this opens a testing modal displaying scannable QR codes for the fictional students above).
3. Take a photo or open the page/QR on your phone, or print a test QR card.
4. Close the modal, click **Start Scanning**, and allow webcam permission when prompted by the browser.
5. Hold the QR code steady inside the reticle.
6. Observe:
   - The student's name, admission number, department, class/section, and entry timestamp appear immediately.
   - **Total Entries Today**, **Unique Students Today**, and **Recent Library Entries** update right away.

### B. Testing Duplicate Scan Suppression
- Keep the same QR code in front of the camera (or re-present it within **15 seconds**).
- The C backend (`qr_scanner.c`) returns HTTP `409 Conflict` with `"Entry already recorded ... (Xs cooldown remaining)"` and does **not** insert a duplicate row in SQLite.

### C. Testing Invalid, Unknown, & Inactive Tokens
Inside the **Demo Test QR Cards** modal (under *Negative / Error Acceptance Test Cases*), you can scan (or click *Simulate Scan*) for:
1. **Inactive Student (`LIB-INACT04`)**: Rejected with HTTP `403` — *"Student status is INACTIVE. Entry rejected."* No visit is saved.
2. **Unknown Token (`LIB-UNKNOWN99`)**: Rejected with HTTP `404` — *"Unknown QR token. No matching student found."* No visit is saved.
3. **Invalid Payload (`NAME:Test Student;ADM:999`)**: Rejected with HTTP `400` because QR codes must contain only a token, not personal data or special characters.

### D. Testing Manual Fallback, History, & Reports
- **Manual Fallback**: Enter `ADM2026001` into the *Manual Admission-Number Fallback* box and click **Verify & Log Entry**.
- **Entry History**: Switch to **Entry History**, search by name (`Aarav`) or admission number (`ADM2026003`), or pick a date (e.g., click **Today**).
- **Reports & Usage**: Switch to **Reports & Usage** to view today's visitor totals, the 7-day SVG bar chart, and the department breakdown.

---

## 9. How the C Backend Files Work (Beginner Guide)

- **`src/main.c`**: The entry point (`main()`). Initializes the QR cooldown module, opens both SQLite databases, registers a `Ctrl+C` shutdown handler, and starts the HTTP server on port `8080`.
- **`src/server.h` & `src/server.c`**: Implements an HTTP/1.1 server using Windows sockets (`Winsock2`). It serves files from `frontend/` (blocking `..` path traversal), checks login sessions (`Authorization: Bearer ...`), parses JSON request bodies, and routes `/api/*` requests to the C modules.
- **`src/qr_scanner.h` & `src/qr_scanner.c`**:
  - `qr_scanner_validate_token()`: Trims whitespace, converts tokens to uppercase, and ensures only safe characters (`A-Z`, `0-9`, `-`, `_`, length 4–48) are accepted.
  - `qr_scanner_is_duplicate()` & `qr_scanner_record_scan()`: Keeps a small in-memory table of recently scanned tokens and blocks repeat inserts within 15 seconds.
- **`src/student_lookup.h` & `src/student_lookup.c`**:
  - Acts as a clean **adapter layer** between the library system and the college's student database.
  - Functions like `student_lookup_by_token()` and `student_lookup_by_admission()` use `sqlite3_prepare_v2()` and `sqlite3_bind_text()` (preventing SQL injection) against `database/demo_students.db`.
  - Later, if the college IT team provides an approved REST API or central SQL view, only `student_lookup.c` needs to be changed.
- **`src/library_db.h` & `src/library_db.c`**:
  - Manages `database/library_visits.db`.
  - `library_db_record_visit()` inserts only `student_reference`, `entry_timestamp`, `scan_station`, and `entry_method` using parameterized SQLite statements — avoiding personal data duplication.
  - `library_db_get_today_counts()` and `library_db_get_daily_stats()` calculate daily entry totals and unique student counts.
- **`src/reports.h` & `src/reports.c`**:
  - Joins visit rows from `library_db` with student display fields from `student_lookup` (`reports_get_entries()`) and computes 7-day department totals (`reports_get_department_breakdown()`).

---

## 10. Troubleshooting

| Issue | Likely Cause | Fix |
| :--- | :--- | :--- |
| **"Webcam Unavailable / Permission Denied"** | Browser blocked camera access or page wasn't opened via `localhost` | Open `http://localhost:8080` in Chrome/Edge, click the camera/lock icon next to the URL, and set Camera to **Allow**. |
| **"Webcam in use by another app"** | Zoom, Teams, Camera app, or another browser tab is using the webcam | Close the other app and click **Start Scanning** again, or use the **Manual Admission-Number Fallback**. |
| **`bind() on port 8080 failed`** | Another program is already using port `8080` | Run `.\library_server.exe 8081` and open `http://localhost:8081`. |
| **Database fails to open or reset** | Missing `database/` permissions or stale file | Ensure you run `.\library_server.exe` from the project root folder. To reset demo data, stop the server (`Ctrl+C`) and delete `database/demo_students.db` and `database/library_visits.db` — they will regenerate automatically on next start. |
| **GCC fails with `sqlite3.c` error** | Missing Windows target flag | Always compile via `mingw32-make` or `build.bat`, which pass `-D_WIN32_WINNT=0x0600 -include src/mingw_sqlite_compat.h`. |
