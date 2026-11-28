/*
 * scanner.js
 * ----------
 * Manages browser webcam capture via getUserMedia and decodes QR codes on
 * video frames using the vendored jsQR library.
 * Implements a short client-side throttle (2.5s per token) so holding a card
 * steady in front of the camera does not flood the C backend, while allowing
 * the C backend's 15s cooldown check to surface "Entry already recorded".
 */
window.WebcamScanner = (function () {
  let stream = null;
  let rafId = null;
  let scanning = false;
  let processingRequest = false;
  let activeVisibleToken = "";
  let lastSeenTokenAt = 0;

  /* Require the card to leave the camera view for 1.5s before re-scanning the same token */
  const ABSENCE_RESET_MS = 1500;

  let videoEl = null;
  let canvasEl = null;
  let ctx = null;
  let onTokenDetected = null;
  let onStatusChange = null;
  let onCameraError = null;

  function init(opts) {
    videoEl = opts.videoEl;
    canvasEl = opts.canvasEl;
    ctx = canvasEl.getContext("2d", { willReadFrequently: true });
    onTokenDetected = opts.onTokenDetected;
    onStatusChange = opts.onStatusChange;
    onCameraError = opts.onCameraError;
  }

  async function listCameras() {
    if (!navigator.mediaDevices || !navigator.mediaDevices.enumerateDevices) {
      return [];
    }
    try {
      const devices = await navigator.mediaDevices.enumerateDevices();
      return devices.filter((d) => d.kind === "videoinput");
    } catch (_) {
      return [];
    }
  }

  function friendlyCameraError(err) {
    const name = (err && err.name) || "";
    if (name === "NotAllowedError" || name === "PermissionDeniedError") {
      return "Camera permission was denied. Allow webcam access in your browser address bar, or use the Manual Admission-Number Fallback below.";
    }
    if (name === "NotFoundError" || name === "DevicesNotFoundError") {
      return "No webcam was detected on this computer. Connect a camera or use the Manual Admission-Number Fallback below.";
    }
    if (name === "NotReadableError" || name === "TrackStartError") {
      return "The webcam is currently in use by another application. Close the other app and try again, or use Manual Fallback.";
    }
    if (name === "SecurityError") {
      return "Webcam access requires localhost or HTTPS. Open this dashboard via http://localhost:8080.";
    }
    return `Unable to start camera (${err && err.message ? err.message : "unknown error"}). Use the Manual Admission-Number Fallback below.`;
  }

  async function start(deviceId = "") {
    if (scanning) return true;

    if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) {
      const msg = "Your browser does not support webcam access (getUserMedia). Use Chrome/Edge via http://localhost:8080 or use Manual Fallback.";
      if (onCameraError) onCameraError(msg);
      return false;
    }

    const constraints = {
      video: deviceId
        ? { deviceId: { exact: deviceId }, width: { ideal: 1280 }, height: { ideal: 720 } }
        : { facingMode: "environment", width: { ideal: 1280 }, height: { ideal: 720 } },
      audio: false,
    };

    try {
      stream = await navigator.mediaDevices.getUserMedia(constraints);
      videoEl.srcObject = stream;
      await videoEl.play();

      scanning = true;
      activeVisibleToken = "";
      lastSeenTokenAt = 0;

      if (onStatusChange) onStatusChange("active");
      rafId = requestAnimationFrame(scanFrame);
      return true;
    } catch (err) {
      stop(true);
      if (onCameraError) onCameraError(friendlyCameraError(err));
      return false;
    }
  }

  function stop(silent = false) {
    scanning = false;
    if (rafId !== null) {
      cancelAnimationFrame(rafId);
      rafId = null;
    }
    if (stream) {
      stream.getTracks().forEach((track) => track.stop());
      stream = null;
    }
    if (videoEl) {
      videoEl.srcObject = null;
    }
    if (!silent && onStatusChange) {
      onStatusChange("standby");
    }
  }

  function isScanning() {
    return scanning;
  }

  async function scanFrame() {
    if (!scanning) return;

    if (videoEl.readyState >= videoEl.HAVE_ENOUGH_DATA && !processingRequest) {
      const w = videoEl.videoWidth;
      const h = videoEl.videoHeight;

      if (w > 0 && h > 0) {
        canvasEl.width = w;
        canvasEl.height = h;
        ctx.drawImage(videoEl, 0, 0, w, h);

        const imageData = ctx.getImageData(0, 0, w, h);
        if (typeof window.jsQR === "function") {
          const code = window.jsQR(imageData.data, w, h, { inversionAttempts: "attemptBoth" });
          const now = Date.now();
          if (code && code.data) {
            const token = code.data.trim();
            lastSeenTokenAt = now;

            if (token !== activeVisibleToken) {
              activeVisibleToken = token;
              processingRequest = true;
              try {
                if (onTokenDetected) {
                  await onTokenDetected(token);
                }
              } finally {
                processingRequest = false;
              }
            }
          } else if (activeVisibleToken && now - lastSeenTokenAt >= ABSENCE_RESET_MS) {
            activeVisibleToken = "";
          }
        }
      }
    }

    if (scanning) {
      rafId = requestAnimationFrame(scanFrame);
    }
  }

  return {
    init,
    listCameras,
    start,
    stop,
    isScanning,
  };
})();
