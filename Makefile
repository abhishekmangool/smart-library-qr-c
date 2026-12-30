CC = gcc
CFLAGS = -std=c99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3
SQLITE_CFLAGS = -O2 -DSQLITE_THREADSAFE=0 -D_WIN32_WINNT=0x0600 -include src/mingw_sqlite_compat.h -w
LDFLAGS = -lws2_32 -ladvapi32

TARGET = library_server.exe

SRCS = src/main.c \
       src/server.c \
       src/security.c \
       src/qr_scanner.c \
       src/student_lookup.c \
       src/library_db.c \
       src/reports.c

OBJS = $(SRCS:.c=.o) vendor/sqlite3/sqlite3.o

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

vendor/sqlite3/sqlite3.o: vendor/sqlite3/sqlite3.c vendor/sqlite3/sqlite3.h
	$(CC) $(SQLITE_CFLAGS) -c vendor/sqlite3/sqlite3.c -o vendor/sqlite3/sqlite3.o

clean:
	del /Q src\*.o vendor\sqlite3\sqlite3.o $(TARGET) 2>nul || exit 0
