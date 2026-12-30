FROM gcc:13-bookworm AS builder

WORKDIR /app
COPY src ./src
COPY vendor ./vendor

RUN gcc -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -w -c vendor/sqlite3/sqlite3.c -o sqlite3.o && \
    gcc -std=gnu99 -O2 -Wall -Wextra -Isrc -Ivendor/sqlite3 \
        src/main.c src/server.c src/security.c src/qr_scanner.c src/student_lookup.c src/library_db.c src/reports.c \
        sqlite3.o -o library_server

FROM debian:bookworm-slim

WORKDIR /app
COPY --from=builder /app/library_server /app/library_server
COPY frontend ./frontend
COPY src ./src
COPY database/schema.sql ./database/schema.sql
COPY database/seed_demo.sql ./database/seed_demo.sql
COPY Makefile ./Makefile

ENV PORT=8080
EXPOSE 8080

CMD ["/app/library_server"]
