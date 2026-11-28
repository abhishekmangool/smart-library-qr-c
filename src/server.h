#ifndef SERVER_H
#define SERVER_H

/*
 * server.h
 * --------
 * Lightweight HTTP/1.1 server built on Windows Winsock2.
 * Serves the static frontend files from `frontend/` and exposes JSON API
 * endpoints for authentication, QR scanning, manual fallback, history, and reports.
 */

/* Start the HTTP server on `port` (blocking loop until server_stop() is called).
 * If `allow_lan` is non-zero, binds to 0.0.0.0 so mobile/LAN devices on the
 * same network can test the app; otherwise binds strictly to 127.0.0.1. */
int server_start(int port, const char *frontend_dir, int allow_lan);

/* Request the server loop to shut down gracefully. */
void server_stop(void);

#endif /* SERVER_H */
