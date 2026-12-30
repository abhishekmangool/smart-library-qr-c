(function () {
  const fileListEl = document.getElementById("file-list");
  const currentFileEl = document.getElementById("current-file");
  const codeViewEl = document.getElementById("code-view");
  const copyBtn = document.getElementById("copy-btn");

  async function loadFile(name) {
    document.querySelectorAll(".file-btn").forEach((b) => {
      b.classList.toggle("active", b.dataset.file === name);
    });
    currentFileEl.textContent = name;
    codeViewEl.textContent = "Loading...";
    const res = await fetch(`/api/source?file=${encodeURIComponent(name)}`, {
      credentials: "same-origin",
    });
    const data = await res.json();
    codeViewEl.textContent = data.success ? data.content : data.message || "Error";
  }

  copyBtn.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(codeViewEl.textContent);
      copyBtn.textContent = "Copied!";
      setTimeout(() => (copyBtn.textContent = "Copy Code"), 1500);
    } catch (_) {}
  });

  (async function init() {
    const res = await fetch("/api/source", { credentials: "same-origin" });
    const data = await res.json();
    const files = data.files || [];
    fileListEl.innerHTML = "";
    files.forEach((f) => {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "file-btn";
      btn.dataset.file = f;
      btn.textContent = f;
      btn.addEventListener("click", () => loadFile(f));
      fileListEl.appendChild(btn);
    });
    if (files.length > 0) loadFile(files[0]);
  })();
})();
