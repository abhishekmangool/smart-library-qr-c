@echo off
echo Compiling SQLite3 amalgamation...
gcc -O2 -DSQLITE_THREADSAFE=0 -D_WIN32_WINNT=0x0600 -include src/mingw_sqlite_compat.h -w -c vendor/sqlite3/sqlite3.c -o vendor/sqlite3/sqlite3.o
if errorlevel 1 goto :error

echo Compiling C backend modules...
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/main.c -o src/main.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/server.c -o src/server.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/security.c -o src/security.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/qr_scanner.c -o src/qr_scanner.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/student_lookup.c -o src/student_lookup.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/library_db.c -o src/library_db.o
if errorlevel 1 goto :error
gcc -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 -c src/reports.c -o src/reports.o
if errorlevel 1 goto :error

echo Linking library_server.exe...
gcc src/main.o src/server.o src/security.o src/qr_scanner.o src/student_lookup.o src/library_db.o src/reports.o vendor/sqlite3/sqlite3.o -o library_server.exe -lws2_32 -ladvapi32
if errorlevel 1 goto :error

echo.
echo Build succeeded! Run library_server.exe to start the server.
exit /b 0

:error
echo.
echo Build failed!
exit /b 1
