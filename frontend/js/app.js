/*
 * app.js
 * ------
 * Main frontend controller for the SmartLib Desk administrator dashboard.
 * Handles login/logout, navigation, live webcam QR scan callbacks,
 * manual fallback entry, entry history search/date filters, reports, and
 * the Demo Test QR Cards testing modal.
 */
(function () {
  const api = window.LibraryAPI;
  const scanner = window.WebcamScanner;
  const reports = window.LibraryReports;

  /* Views & shell elements */
  const loginView = document.getElementById("login-view");
  const appView = document.getElementById("app-view");
  const loginForm = document.getElementById("login-form");
  const loginUser = document.getElementById("login-username");
  const loginPass = document.getElementById("login-password");
  const loginErr = document.getElementById("login-error");
  const loginHealthDot = document.getElementById("login-health-dot");
  const loginHealthText = document.getElementById("login-health-text");

  const sidebar = document.getElementById("sidebar");
  const sidebarBackdrop = document.getElementById("sidebar-backdrop");
  const navItems = document.querySelectorAll(".nav-item[data-view]");
  const viewSections = {
    scanner: document.getElementById("view-scanner"),
    history: document.getElementById("view-history"),
    reports: document.getElementById("view-reports"),
  };

  const pageTitle = document.getElementById("page-title");
  const pageSubtitle = document.getElementById("page-subtitle");

  /* Scanner & Desk elements */
  const startScanBtn = document.getElementById("start-scan-btn");
  const stopScanBtn = document.getElementById("stop-scan-btn");
  const cameraSelect = document.getElementById("camera-select");
  const scanReticle = document.getElementById("scan-reticle");
  const cameraPlaceholder = document.getElementById("camera-placeholder");
  const cameraPlaceholderTitle = document.getElementById("camera-placeholder-title");
  const cameraPlaceholderText = document.getElementById("camera-placeholder-text");
  const cameraErrorBanner = document.getElementById("camera-error-banner");

  const globalScanPill = document.getElementById("global-scan-pill");
  const globalScanPillText = document.getElementById("global-scan-pill-text");
  const kpiTotalToday = document.getElementById("kpi-total-today");
  const kpiUniqueToday = document.getElementById("kpi-unique-today");
  const kpiScannerStatus = document.getElementById("kpi-scanner-status");
  const kpiScannerSub = document.getElementById("kpi-scanner-sub");
  const kpiCooldown = document.getElementById("kpi-cooldown");

  const resultCard = document.getElementById("scan-result-card");
  const resultBadge = document.getElementById("result-badge");
  const resultBanner = document.getElementById("result-banner");
  const studentDetailsPanel = document.getElementById("student-details-panel");
  const resAvatar = document.getElementById("res-avatar");
  const resName = document.getElementById("res-name");
  const resAdm = document.getElementById("res-adm");
  const resDept = document.getElementById("res-dept");
  const resClass = document.getElementById("res-class");
  const resTime = document.getElementById("res-time");
  const resVisitId = document.getElementById("res-visit-id");
  const recentEntriesBody = document.getElementById("recent-entries-body");

  const manualEntryForm = document.getElementById("manual-entry-form");
  const manualAdmInput = document.getElementById("manual-admission-input");

  /* History elements */
  const historySearch = document.getElementById("history-search");
  const historyDate = document.getElementById("history-date");
  const historyCountBadge = document.getElementById("history-count-badge");
  const historyTableBody = document.getElementById("history-table-body");

  /* Demo modal elements */
  const demoModal = document.getElementById("demo-qr-modal");
  const demoQrGrid = document.getElementById("demo-qr-grid");
  const demoErrorQrGrid = document.getElementById("demo-error-qr-grid");

  function escapeHtml(str) {
    return String(str || "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function todayIsoLocal() {
    const d = new Date();
    const y = d.getFullYear();
    const m = String(d.getMonth() + 1).padStart(2, "0");
    const day = String(d.getDate()).padStart(2, "0");
    return `${y}-${m}-${day}`;
  }

  function updateClock() {
    const now = new Date();
    document.getElementById("live-date").textContent = now.toLocaleDateString(undefined, {
      weekday: "short",
      year: "numeric",
      month: "short",
      day: "numeric",
    });
    document.getElementById("live-time").textContent = now.toLocaleTimeString();
  }

  /* ----------------------------------------------------------------------- */
  /* Health Check & Auth                                                     */
  /* ----------------------------------------------------------------------- */
  async function checkLoginHealth() {
    try {
      const res = await api.health();
      if (res.ok && res.data.library_db && res.data.student_lookup) {
        loginHealthDot.className = "status-dot dot-ok";
        loginHealthText.textContent = `C Backend Ready · ${res.data.lookup_mode}`;
      } else {
        loginHealthDot.className = "status-dot dot-err";
        loginHealthText.textContent = "Backend connected, but SQLite database reported an error.";
      }
    } catch (err) {
      loginHealthDot.className = "status-dot dot-err";
      loginHealthText.textContent = err.message;
    }
  }

  function showLoginScreen(reasonMsg = "") {
    scanner.stop(true);
    appView.classList.add("hidden");
    loginView.classList.remove("hidden");
    if (reasonMsg) {
      loginErr.textContent = reasonMsg;
      loginErr.classList.remove("hidden");
    } else {
      loginErr.classList.add("hidden");
    }
    checkLoginHealth();
  }

  async function enterDashboard() {
    loginView.classList.add("hidden");
    appView.classList.remove("hidden");
    document.getElementById("admin-name-label").textContent = api.getUsername();
    await populateCameras();
    await loadDashboard();
    switchView("scanner");
  }

  loginForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    loginErr.classList.add("hidden");
    const btn = document.getElementById("login-submit-btn");
    btn.disabled = true;

    try {
      const res = await api.login(loginUser.value.trim(), loginPass.value);
      if (res.ok && (res.data.csrf_token || res.data.token)) {
        api.setSession(res.data.csrf_token || res.data.token, res.data.admin?.username || loginUser.value.trim());
        await enterDashboard();
      } else {
        loginErr.textContent = res.data.message || "Invalid credentials.";
        loginErr.classList.remove("hidden");
      }
    } catch (err) {
      loginErr.textContent = err.message;
      loginErr.classList.remove("hidden");
    } finally {
      btn.disabled = false;
    }
  });

  document.getElementById("fill-demo-creds").addEventListener("click", () => {
    loginUser.value = "admin";
    loginPass.value = "library2026";
  });

  document.getElementById("logout-btn").addEventListener("click", async () => {
    try {
      await api.logout();
    } catch (_) {}
    api.clearSession();
    showLoginScreen();
  });

  window.addEventListener("smartlib:unauthorized", () => {
    showLoginScreen("Your session expired. Please sign in again.");
  });

  /* ----------------------------------------------------------------------- */
  /* Navigation                                                              */
  /* ----------------------------------------------------------------------- */
  const VIEW_META = {
    scanner: {
      title: "QR Scanner & Entry Desk",
      subtitle: "Present student ID card QR code to the fixed desk webcam",
    },
    history: {
      title: "Library Entry History",
      subtitle: "Search recorded visits by student name, admission number, or date",
    },
    reports: {
      title: "Reports & Usage Analytics",
      subtitle: "Daily visitor statistics and 7-day library entry trends",
    },
  };

  function closeMobileSidebar() {
    sidebar.classList.remove("open");
    sidebarBackdrop.classList.add("hidden");
  }

  function switchView(viewName) {
    navItems.forEach((btn) => {
      btn.classList.toggle("active", btn.dataset.view === viewName);
    });
    Object.entries(viewSections).forEach(([key, sec]) => {
      sec.classList.toggle("hidden", key !== viewName);
      sec.classList.toggle("active", key === viewName);
    });
    pageTitle.textContent = VIEW_META[viewName].title;
    pageSubtitle.textContent = VIEW_META[viewName].subtitle;
    closeMobileSidebar();

    if (viewName === "scanner") {
      loadDashboard();
    } else if (viewName === "history") {
      loadHistory();
    } else if (viewName === "reports") {
      loadReports();
    }
  }

  navItems.forEach((btn) => {
    btn.addEventListener("click", () => switchView(btn.dataset.view));
  });

  document.getElementById("go-history-btn").addEventListener("click", () => switchView("history"));
  document.getElementById("mobile-menu-btn").addEventListener("click", () => {
    sidebar.classList.add("open");
    sidebarBackdrop.classList.remove("hidden");
  });
  sidebarBackdrop.addEventListener("click", closeMobileSidebar);

  /* ----------------------------------------------------------------------- */
  /* Scanner & Verification Result Handling                                  */
  /* ----------------------------------------------------------------------- */
  scanner.init({
    videoEl: document.getElementById("scanner-video"),
    canvasEl: document.getElementById("scanner-canvas"),
    onTokenDetected: handleScannedToken,
    onStatusChange: updateScannerUiState,
    onCameraError: handleCameraFailure,
  });

  async function populateCameras() {
    const cams = await scanner.listCameras();
    if (cams.length > 1) {
      cameraSelect.innerHTML = cams
        .map((c, idx) => `<option value="${escapeHtml(c.deviceId)}">${escapeHtml(c.label || `Camera ${idx + 1}`)}</option>`)
        .join("");
      cameraSelect.classList.remove("hidden");
    } else {
      cameraSelect.classList.add("hidden");
    }
  }

  function updateScannerUiState(state) {
    if (state === "active") {
      startScanBtn.classList.add("hidden");
      stopScanBtn.classList.remove("hidden");
      cameraPlaceholder.classList.add("hidden");
      scanReticle.classList.remove("hidden");
      cameraErrorBanner.classList.add("hidden");

      globalScanPill.className = "pill pill-active";
      globalScanPillText.textContent = "Scanner Active";
      kpiScannerStatus.textContent = "Scanning";
      kpiScannerSub.textContent = "Webcam ready for ID cards";
    } else if (state === "error") {
      startScanBtn.classList.remove("hidden");
      stopScanBtn.classList.add("hidden");
      cameraPlaceholder.classList.remove("hidden");
      scanReticle.classList.add("hidden");

      globalScanPill.className = "pill pill-error";
      globalScanPillText.textContent = "Camera Unavailable";
      kpiScannerStatus.textContent = "Unavailable";
      kpiScannerSub.textContent = "Use manual admission fallback";
    } else {
      startScanBtn.classList.remove("hidden");
      stopScanBtn.classList.add("hidden");
      cameraPlaceholder.classList.remove("hidden");
      cameraPlaceholderTitle.textContent = "Webcam Preview Off";
      cameraPlaceholderText.innerHTML =
        "Click <strong>Start Scanning</strong> to turn on the administrator desk webcam and read student ID QR codes.";
      scanReticle.classList.add("hidden");

      globalScanPill.className = "pill pill-neutral";
      globalScanPillText.textContent = "Scanner Standby";
      kpiScannerStatus.textContent = "Standby";
      kpiScannerSub.textContent = "Click Start Scanning to activate";
    }
  }

  function handleCameraFailure(message) {
    updateScannerUiState("error");
    cameraPlaceholderTitle.textContent = "Webcam Unavailable";
    cameraPlaceholderText.textContent = message;
    cameraErrorBanner.textContent = message;
    cameraErrorBanner.classList.remove("hidden");
  }

  startScanBtn.addEventListener("click", async () => {
    cameraErrorBanner.classList.add("hidden");
    const ok = await scanner.start(cameraSelect.value || "");
    if (ok) {
      await populateCameras();
    }
  });

  stopScanBtn.addEventListener("click", () => {
    scanner.stop();
  });

  cameraSelect.addEventListener("change", async () => {
    if (scanner.isScanning()) {
      scanner.stop(true);
      await scanner.start(cameraSelect.value);
    }
  });

  function flashReticle(stateClass) {
    scanReticle.classList.remove("reticle-success", "reticle-warning", "reticle-error");
    scanReticle.classList.add(stateClass);
    setTimeout(() => {
      scanReticle.classList.remove("reticle-success", "reticle-warning", "reticle-error");
    }, 1400);
  }

  function renderScanResult(type, badgeLabel, message, student = null, visit = null) {
    resultCard.classList.remove("result-idle", "result-success", "result-warning", "result-error");
    resultCard.classList.add(`result-${type}`);

    const badgeMap = {
      success: "badge-success",
      warning: "badge-warning",
      error: "badge-error",
      idle: "badge-neutral",
    };
    resultBadge.className = `badge ${badgeMap[type] || "badge-neutral"}`;
    resultBadge.textContent = badgeLabel;
    resultBanner.textContent = message;

    if (student) {
      studentDetailsPanel.classList.remove("hidden");
      resAvatar.textContent = (student.student_name || "S").trim().charAt(0).toUpperCase();
      resName.textContent = student.student_name || "--";
      resAdm.textContent = `${student.admission_number || "--"}${student.is_active === false ? " · INACTIVE" : ""}`;
      resDept.textContent = student.department || "--";
      resClass.textContent = student.class_section || "--";
      resTime.textContent = visit ? visit.entry_timestamp : "Not recorded";
      resVisitId.textContent = visit
        ? `#${visit.visit_id} (${visit.entry_method === "MANUAL_FALLBACK" ? "Manual" : "QR Scan"})`
        : "Rejected";
    } else {
      studentDetailsPanel.classList.add("hidden");
    }
  }

  function applyEntryApiResponse(res) {
    const data = res.data || {};
    if (res.ok && data.success) {
      flashReticle("reticle-success");
      renderScanResult(
        "success",
        "Entry Recorded",
        data.message || "Entry recorded successfully.",
        data.student,
        data.visit
      );
      loadDashboard();
      return;
    }

    if (res.status === 409 || data.code === "DUPLICATE_SCAN") {
      flashReticle("reticle-warning");
      resultCard.classList.remove("result-idle", "result-success", "result-warning", "result-error");
      resultCard.classList.add("result-warning");
      resultBadge.className = "badge badge-warning";
      resultBadge.textContent = "Duplicate Suppressed";
      resultBanner.textContent = data.message || "Entry already recorded.";
      return;
    }

    flashReticle("reticle-error");
    const badge = data.code === "INACTIVE_STUDENT" ? "Inactive Student" : "Entry Rejected";
    renderScanResult(
      "error",
      badge,
      data.message || "Token validation failed. Entry not recorded.",
      data.student || null,
      null
    );
  }

  async function handleScannedToken(token) {
    try {
      const res = await api.scanToken(token);
      applyEntryApiResponse(res);
    } catch (err) {
      flashReticle("reticle-error");
      renderScanResult("error", "Backend Error", err.message, null, null);
    }
  }

  manualEntryForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const adm = manualAdmInput.value.trim();
    if (!adm) return;

    const btn = document.getElementById("manual-entry-btn");
    btn.disabled = true;
    try {
      const res = await api.manualEntry(adm);
      applyEntryApiResponse(res);
      if (res.ok) {
        manualAdmInput.value = "";
      }
    } catch (err) {
      renderScanResult("error", "Backend Error", err.message, null, null);
    } finally {
      btn.disabled = false;
    }
  });

  /* ----------------------------------------------------------------------- */
  /* Dashboard & History Data Loading                                        */
  /* ----------------------------------------------------------------------- */
  function methodBadge(method) {
    if (method === "MANUAL_FALLBACK") {
      return `<span class="badge badge-info">Manual</span>`;
    }
    return `<span class="badge badge-success">QR Scan</span>`;
  }

  async function loadDashboard() {
    try {
      const res = await api.dashboard();
      if (!res.ok) return;
      const d = res.data;

      kpiTotalToday.textContent = d.total_entries_today ?? 0;
      kpiUniqueToday.textContent = d.unique_students_today ?? 0;
      kpiCooldown.textContent = `${d.cooldown_seconds ?? 15}s`;

      document.getElementById("lookup-mode-label").textContent = d.lookup_mode || "Demo Local SQLite";
      const ok = d.library_db_available && d.student_lookup_available;
      document.getElementById("backend-status-dot").className = `status-dot ${ok ? "dot-ok" : "dot-err"}`;
      document.getElementById("backend-status-label").textContent = ok ? "C Backend Online" : "Database Error";

      const list = d.recent_entries || [];
      if (list.length === 0) {
        recentEntriesBody.innerHTML = `<tr><td colspan="4" class="empty-cell">No entries recorded yet.</td></tr>`;
      } else {
        recentEntriesBody.innerHTML = list
          .map(
            (row) => `
            <tr>
              <td><strong>${escapeHtml(row.student_name)}</strong></td>
              <td><code>${escapeHtml(row.admission_number)}</code></td>
              <td>${escapeHtml(row.entry_timestamp)}</td>
              <td>${methodBadge(row.entry_method)}</td>
            </tr>
          `
          )
          .join("");
      }
    } catch (err) {
      document.getElementById("backend-status-dot").className = "status-dot dot-err";
      document.getElementById("backend-status-label").textContent = "Backend Offline";
    }
  }

  async function loadHistory() {
    const q = historySearch.value.trim();
    const dt = historyDate.value;
    historyTableBody.innerHTML = `<tr><td colspan="7" class="empty-cell">Loading entries...</td></tr>`;

    try {
      const res = await api.entries(q, dt, 150);
      if (!res.ok) {
        historyTableBody.innerHTML = `<tr><td colspan="7" class="empty-cell">${escapeHtml(res.data.message || "Error loading entries.")}</td></tr>`;
        return;
      }

      const entries = res.data.entries || [];
      historyCountBadge.textContent = `${entries.length} record${entries.length === 1 ? "" : "s"}`;

      if (entries.length === 0) {
        historyTableBody.innerHTML = `<tr><td colspan="7" class="empty-cell">No matching library entries found.</td></tr>`;
        return;
      }

      historyTableBody.innerHTML = entries
        .map(
          (row) => `
          <tr>
            <td>#${row.visit_id}</td>
            <td><strong>${escapeHtml(row.student_name)}</strong></td>
            <td><code>${escapeHtml(row.admission_number)}</code></td>
            <td>${escapeHtml(row.department)}</td>
            <td>${escapeHtml(row.class_section)}</td>
            <td>${escapeHtml(row.entry_timestamp)}</td>
            <td>${methodBadge(row.entry_method)}</td>
          </tr>
        `
        )
        .join("");
    } catch (err) {
      historyTableBody.innerHTML = `<tr><td colspan="7" class="empty-cell">${escapeHtml(err.message)}</td></tr>`;
    }
  }

  document.getElementById("history-refresh-btn").addEventListener("click", loadHistory);
  historySearch.addEventListener("keydown", (e) => {
    if (e.key === "Enter") loadHistory();
  });
  historyDate.addEventListener("change", loadHistory);
  document.getElementById("history-today-btn").addEventListener("click", () => {
    historyDate.value = todayIsoLocal();
    loadHistory();
  });
  document.getElementById("history-clear-btn").addEventListener("click", () => {
    historySearch.value = "";
    historyDate.value = "";
    loadHistory();
  });

  /* ----------------------------------------------------------------------- */
  /* Reports Loading                                                         */
  /* ----------------------------------------------------------------------- */
  async function loadReports() {
    try {
      const res = await api.reports(7);
      if (!res.ok) return;
      const d = res.data;
      const daily = d.daily_stats || [];

      document.getElementById("rep-total-today").textContent = d.total_entries_today ?? 0;
      document.getElementById("rep-unique-today").textContent = d.unique_students_today ?? 0;

      const total7 = daily.reduce((sum, x) => sum + x.total_entries, 0);
      document.getElementById("rep-7day-total").textContent = total7;

      const peak = daily.reduce(
        (best, cur) => (cur.total_entries > best.total_entries ? cur : best),
        { date: "--", total_entries: 0 }
      );
      document.getElementById("rep-peak-day").textContent = `${peak.total_entries} entries`;
      document.getElementById("rep-peak-sub").textContent = peak.date !== "--" ? `On ${peak.date}` : "No data";

      reports.renderChart(document.getElementById("usage-chart-container"), daily);
      reports.renderDepartments(document.getElementById("dept-breakdown-list"), d.departments || []);
      reports.renderDailyTable(document.getElementById("daily-stats-body"), daily);
    } catch (_) {}
  }

  document.getElementById("reports-refresh-btn").addEventListener("click", loadReports);

  /* ----------------------------------------------------------------------- */
  /* Demo Test QR Cards Modal                                                */
  /* ----------------------------------------------------------------------- */
  function createQrCard({ title, subtitle, payload, badgeHtml, allowTestTrigger = true }) {
    const card = document.createElement("div");
    card.className = "demo-qr-card";

    const qrBox = document.createElement("div");
    qrBox.className = "qr-canvas-box";
    card.appendChild(qrBox);

    if (typeof window.QRCode === "function") {
      new window.QRCode(qrBox, {
        text: payload,
        width: 140,
        height: 140,
        colorDark: "#0f172a",
        colorLight: "#ffffff",
        correctLevel: window.QRCode.CorrectLevel.M,
      });
    } else {
      qrBox.textContent = payload;
    }

    const info = document.createElement("div");
    info.innerHTML = `
      <div class="demo-qr-name">${escapeHtml(title)}</div>
      <div class="demo-qr-meta">${escapeHtml(subtitle)}</div>
    `;
    card.appendChild(info);

    if (badgeHtml) {
      const b = document.createElement("div");
      b.innerHTML = badgeHtml;
      card.appendChild(b);
    }

    const payloadEl = document.createElement("div");
    payloadEl.className = "demo-qr-payload";
    payloadEl.textContent = `Token: ${payload}`;
    card.appendChild(payloadEl);

    if (allowTestTrigger) {
      const testBtn = document.createElement("button");
      testBtn.type = "button";
      testBtn.className = "btn btn-outline btn-sm";
      testBtn.textContent = "Simulate Scan (No Camera)";
      testBtn.addEventListener("click", async () => {
        closeDemoModal();
        switchView("scanner");
        await handleScannedToken(payload);
      });
      card.appendChild(testBtn);
    }

    return card;
  }

  async function openDemoModal() {
    demoModal.classList.remove("hidden");
    demoQrGrid.innerHTML = `<div class="empty-cell">Loading fictional test records...</div>`;
    demoErrorQrGrid.innerHTML = "";

    try {
      const res = await api.demoStudents();
      if (!res.ok) {
        demoQrGrid.innerHTML = `<div class="alert alert-error">${escapeHtml(res.data.message || "Failed to load demo students.")}</div>`;
        return;
      }

      const students = res.data.students || [];
      demoQrGrid.innerHTML = "";

      students
        .filter((s) => s.is_active)
        .forEach((s) => {
          demoQrGrid.appendChild(
            createQrCard({
              title: s.student_name,
              subtitle: `${s.admission_number} · ${s.class_section}`,
              payload: s.qr_token,
              badgeHtml: `<span class="badge badge-success">Active Student</span>`,
            })
          );
        });

      const inactive = students.find((s) => !s.is_active);
      if (inactive) {
        demoErrorQrGrid.appendChild(
          createQrCard({
            title: `${inactive.student_name} (Inactive)`,
            subtitle: `${inactive.admission_number} · Must reject entry`,
            payload: inactive.qr_token,
            badgeHtml: `<span class="badge badge-error">Inactive Record</span>`,
          })
        );
      }

      demoErrorQrGrid.appendChild(
        createQrCard({
          title: "Unregistered QR Token",
          subtitle: "Token not present in student DB",
          payload: "LIB-UNKNOWN99",
          badgeHtml: `<span class="badge badge-error">Unknown Token</span>`,
        })
      );

      demoErrorQrGrid.appendChild(
        createQrCard({
          title: "Invalid PII Payload",
          subtitle: "Contains personal info / invalid chars",
          payload: "NAME:Test Student;ADM:999",
          badgeHtml: `<span class="badge badge-warning">Format Rejected</span>`,
        })
      );
    } catch (err) {
      demoQrGrid.innerHTML = `<div class="alert alert-error">${escapeHtml(err.message)}</div>`;
    }
  }

  function closeDemoModal() {
    demoModal.classList.add("hidden");
  }

  document.getElementById("open-demo-qr-btn").addEventListener("click", openDemoModal);
  document.getElementById("inline-demo-qr-link").addEventListener("click", openDemoModal);
  document.getElementById("close-demo-modal").addEventListener("click", closeDemoModal);
  demoModal.addEventListener("click", (e) => {
    if (e.target === demoModal) closeDemoModal();
  });

  /* ----------------------------------------------------------------------- */
  /* Bootstrap                                                               */
  /* ----------------------------------------------------------------------- */
  updateClock();
  setInterval(updateClock, 1000);

  if (api.getToken()) {
    api
      .dashboard()
      .then((res) => {
        if (res.ok) {
          enterDashboard();
        } else {
          api.clearSession();
          showLoginScreen();
        }
      })
      .catch(() => {
        showLoginScreen();
      });
  } else {
    showLoginScreen();
  }
})();
