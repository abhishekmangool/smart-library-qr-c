#include "library_db.h"
#include "qr_scanner.h"
#include "security.h"
#include "server.h"
#include "student_lookup.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/stat.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_PORT 8080
#define DEMO_STUDENTS_DB_PATH "database/demo_students.db"
#define LIBRARY_VISITS_DB_PATH "database/library_visits.db"
#define FRONTEND_DIR "frontend"

#ifdef _WIN32
static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_CLOSE_EVENT || ctrl_type == CTRL_BREAK_EVENT) {
        printf("\n[main] Shutting down Smart Library server...\n");
        server_stop();
        return TRUE;
    }
    return FALSE;
}
#else
static void posix_signal_handler(int sig) {
    (void)sig;
    printf("\n[main] Shutting down Smart Library server...\n");
    server_stop();
}
#endif

int main(int argc, char *argv[]) {
    int port = DEFAULT_PORT;
    int allow_lan = 0;

    const char *env_port = getenv("PORT");
    if (env_port != NULL && env_port[0] != '\0') {
        int parsed = atoi(env_port);
        if (parsed > 0 && parsed <= 65535) {
            port = parsed;
            allow_lan = 1; /* Cloud container hosts expect 0.0.0.0:$PORT */
        }
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--lan") == 0) {
            allow_lan = 1;
        } else {
            int parsed = atoi(argv[i]);
            if (parsed > 0 && parsed <= 65535) {
                port = parsed;
            }
        }
    }

#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    CreateDirectoryA("database", NULL);
#else
    umask(0077); /* Restrict created SQLite DBs and security.log to owner-only (0600) */
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, posix_signal_handler);
    signal(SIGTERM, posix_signal_handler);
    mkdir("database", 0700);
#endif

    security_init();

    printf("============================================================\n");
    printf("  QR-Based Smart Library Entry Management System (C Backend)\n");
    printf("============================================================\n");

    /* 1. Initialize QR token validation & duplicate-suppression module */
    qr_scanner_init(QR_DEFAULT_COOLDOWN_SECONDS);
    printf("[main] QR cooldown suppression: %d seconds\n", qr_scanner_get_cooldown_seconds());

    /* 2. Initialize decoupled student lookup adapter (demo SQLite simulation) */
    if (student_lookup_init(DEMO_STUDENTS_DB_PATH) != 0) {
        fprintf(stderr, "[main] ERROR: Could not initialize student lookup module (%s).\n",
                DEMO_STUDENTS_DB_PATH);
        return 1;
    }
    printf("[main] Student lookup source: %s\n", student_lookup_mode_name());

    /* 3. Initialize library visit SQLite database */
    if (library_db_init(LIBRARY_VISITS_DB_PATH) != 0) {
        fprintf(stderr, "[main] ERROR: Could not initialize library visit database (%s).\n",
                LIBRARY_VISITS_DB_PATH);
        student_lookup_close();
        return 1;
    }
    printf("[main] Library visits SQLite DB: %s\n", LIBRARY_VISITS_DB_PATH);

    /* 4. Start blocking HTTP server */
    int rc = server_start(port, FRONTEND_DIR, allow_lan);

    /* 5. Clean shutdown */
    library_db_close();
    student_lookup_close();
    printf("[main] Databases closed cleanly. Goodbye.\n");

    return (rc == 0) ? 0 : 1;
}
