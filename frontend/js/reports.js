/*
 * reports.js
 * ----------
 * Renders the 7-day library usage SVG chart, department breakdown bars,
 * and daily statistics table using data from GET /api/reports.
 */
window.LibraryReports = (function () {
  function escapeHtml(str) {
    return String(str || "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function formatDayName(dateStr) {
    const parts = String(dateStr).split("-");
    if (parts.length !== 3) return dateStr;
    const d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]));
    return d.toLocaleDateString(undefined, { weekday: "short" });
  }

  function formatShortDate(dateStr) {
    const parts = String(dateStr).split("-");
    if (parts.length !== 3) return dateStr;
    const d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]));
    return d.toLocaleDateString(undefined, { month: "short", day: "numeric" });
  }

  function renderChart(containerEl, dailyStats) {
    if (!dailyStats || dailyStats.length === 0) {
      containerEl.innerHTML = `<div class="empty-cell">No usage data available for the selected range.</div>`;
      return;
    }

    const width = 660;
    const height = 240;
    const padLeft = 36;
    const padRight = 16;
    const padTop = 20;
    const padBottom = 42;
    const plotW = width - padLeft - padRight;
    const plotH = height - padTop - padBottom;

    const maxVal = Math.max(
      4,
      ...dailyStats.map((d) => Math.max(d.total_entries, d.unique_students))
    );
    const niceMax = Math.ceil(maxVal / 2) * 2;
    const groupW = plotW / dailyStats.length;
    const barW = Math.min(24, Math.max(10, (groupW - 20) / 2));

    let gridLines = "";
    const steps = 4;
    for (let i = 0; i <= steps; i++) {
      const val = Math.round((niceMax / steps) * i);
      const y = padTop + plotH - (val / niceMax) * plotH;
      gridLines += `
        <line x1="${padLeft}" y1="${y}" x2="${width - padRight}" y2="${y}" stroke="#e2e8f0" stroke-dasharray="${i === 0 ? "0" : "3 3"}" />
        <text x="${padLeft - 8}" y="${y + 4}" text-anchor="end" font-size="11" fill="#64748b">${val}</text>
      `;
    }

    let bars = "";
    dailyStats.forEach((d, idx) => {
      const cx = padLeft + idx * groupW + groupW / 2;
      const totalH = (d.total_entries / niceMax) * plotH;
      const uniqH = (d.unique_students / niceMax) * plotH;

      const x1 = cx - barW - 2;
      const y1 = padTop + plotH - totalH;
      const x2 = cx + 2;
      const y2 = padTop + plotH - uniqH;

      bars += `
        <g>
          <rect x="${x1}" y="${y1}" width="${barW}" height="${Math.max(0, totalH)}" rx="3" fill="#0f766e">
            <title>${escapeHtml(d.date)}: ${d.total_entries} total entries</title>
          </rect>
          <rect x="${x2}" y="${y2}" width="${barW}" height="${Math.max(0, uniqH)}" rx="3" fill="#38bdf8">
            <title>${escapeHtml(d.date)}: ${d.unique_students} unique students</title>
          </rect>
          <text x="${cx}" y="${padTop + plotH + 16}" text-anchor="middle" font-size="11" font-weight="600" fill="#334155">${escapeHtml(formatDayName(d.date))}</text>
          <text x="${cx}" y="${padTop + plotH + 30}" text-anchor="middle" font-size="10" fill="#64748b">${escapeHtml(formatShortDate(d.date))}</text>
        </g>
      `;
    });

    containerEl.innerHTML = `
      <svg viewBox="0 0 ${width} ${height}" width="100%" height="100%" role="img" aria-label="7-day library usage bar chart">
        ${gridLines}
        ${bars}
      </svg>
    `;
  }

  function renderDepartments(containerEl, departments) {
    if (!departments || departments.length === 0) {
      containerEl.innerHTML = `<div class="empty-cell">No department activity recorded in the last 7 days.</div>`;
      return;
    }
    const maxCount = Math.max(1, ...departments.map((d) => d.count));
    containerEl.innerHTML = departments
      .map((d) => {
        const pct = Math.round((d.count / maxCount) * 100);
        return `
          <div class="dept-row">
            <div class="dept-row-head">
              <span>${escapeHtml(d.department)}</span>
              <strong>${d.count}</strong>
            </div>
            <div class="dept-bar-bg">
              <div class="dept-bar-fill" style="width:${pct}%"></div>
            </div>
          </div>
        `;
      })
      .join("");
  }

  function renderDailyTable(tbodyEl, dailyStats) {
    if (!dailyStats || dailyStats.length === 0) {
      tbodyEl.innerHTML = `<tr><td colspan="4" class="empty-cell">No records found.</td></tr>`;
      return;
    }
    const rows = [...dailyStats].reverse();
    tbodyEl.innerHTML = rows
      .map(
        (d) => `
        <tr>
          <td><code>${escapeHtml(d.date)}</code></td>
          <td>${escapeHtml(formatDayName(d.date))}</td>
          <td><strong>${d.total_entries}</strong></td>
          <td>${d.unique_students}</td>
        </tr>
      `
      )
      .join("");
  }

  return {
    renderChart,
    renderDepartments,
    renderDailyTable,
  };
})();
