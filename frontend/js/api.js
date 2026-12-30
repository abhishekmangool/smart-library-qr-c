/*
 * api.js
 * ------
 * Lightweight fetch wrapper for communicating with the C HTTP backend.
 * Session authentication uses an HttpOnly SameSite=Strict cookie (`smartlib_sid`),
 * while `sessionStorage` stores only the anti-CSRF token and display username.
 */
window.LibraryAPI = (function () {
  const CSRF_KEY = "smartlib_csrf_token";
  const USER_KEY = "smartlib_admin_user";

  function getToken() {
    return sessionStorage.getItem(CSRF_KEY) || "";
  }

  function setSession(csrfToken, username) {
    sessionStorage.setItem(CSRF_KEY, csrfToken || "");
    sessionStorage.setItem(USER_KEY, username || "admin");
  }

  function clearSession() {
    sessionStorage.removeItem(CSRF_KEY);
    sessionStorage.removeItem(USER_KEY);
  }

  function getUsername() {
    return sessionStorage.getItem(USER_KEY) || "admin";
  }

  async function request(path, options = {}) {
    const method = (options.method || "GET").toUpperCase();
    const headers = Object.assign({ "Content-Type": "application/json" }, options.headers || {});
    const csrf = getToken();
    if (csrf && method !== "GET" && method !== "HEAD") {
      headers["X-CSRF-Token"] = csrf;
    }

    let response;
    try {
      response = await fetch(
        path,
        Object.assign({}, options, {
          headers,
          credentials: "same-origin",
        })
      );
    } catch (networkErr) {
      const err = new Error("Cannot reach the C backend server. Ensure library_server.exe is running.");
      err.status = 0;
      err.code = "BACKEND_UNREACHABLE";
      throw err;
    }

    let data = {};
    try {
      data = await response.json();
    } catch (_) {
      data = { success: false, message: `Unexpected server response (${response.status})` };
    }

    if (response.status === 401 && path !== "/api/login") {
      clearSession();
      window.dispatchEvent(new CustomEvent("smartlib:unauthorized"));
    }

    return { ok: response.ok, status: response.status, data };
  }

  return {
    getToken,
    setSession,
    clearSession,
    getUsername,
    health: () => request("/api/health", { method: "GET" }),
    login: (username, password) =>
      request("/api/login", {
        method: "POST",
        body: JSON.stringify({ username, password }),
      }),
    logout: () => request("/api/logout", { method: "POST" }),
    dashboard: () => request("/api/dashboard", { method: "GET" }),
    scanToken: (token) =>
      request("/api/scan", {
        method: "POST",
        body: JSON.stringify({ token }),
      }),
    manualEntry: (admissionNo) =>
      request("/api/manual-entry", {
        method: "POST",
        body: JSON.stringify({ admission_no: admissionNo }),
      }),
    entries: (query = "", date = "", limit = 100) => {
      const params = new URLSearchParams();
      if (query) params.set("q", query);
      if (date) params.set("date", date);
      params.set("limit", String(limit));
      return request(`/api/entries?${params.toString()}`, { method: "GET" });
    },
    reports: (days = 7) => request(`/api/reports?days=${days}`, { method: "GET" }),
    demoStudents: () => request("/api/demo/students", { method: "GET" }),
  };
})();
