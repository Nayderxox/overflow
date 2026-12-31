(() => {
  "use strict";

  const canvas = document.getElementById("canvas");
  const ctx = canvas.getContext("2d");
  const hudStats = document.getElementById("hud-stats");
  const metricsPanel = document.getElementById("metrics-panel");
  const mlPanel = document.getElementById("ml-panel");
  const logEl = document.getElementById("log");

  let snapshot = null;
  let playing = true;
  let timer = null;

  const WARDS = [
    { name: "AE_TRIAGE", x0: 2, y0: 13, x1: 7, y1: 17, color: "#1e3a5f", label: "A&E Triage" },
    { name: "AE_RESUS", x0: 2, y0: 2, x1: 8, y1: 7, color: "#5f1e2e", label: "A&E Resus" },
    { name: "AMU", x0: 10, y0: 12, x1: 16, y1: 17, color: "#1e4b52", label: "AMU" },
    { name: "HAEM_WARD", x0: 11, y0: 2, x1: 18, y1: 7, color: "#43285c", label: "Haematology" },
    { name: "HAEM_LAB", x0: 19, y0: 12, x1: 24, y1: 17, color: "#5c4318", label: "Haem Lab" },
    { name: "ICU", x0: 21, y0: 2, x1: 28, y1: 7, color: "#5c1f1f", label: "ICU" },
    { name: "DISCHARGE", x0: 27, y0: 13, x1: 30, y1: 17, color: "#194d38", label: "Discharge" },
  ];

  function appendLog(msg) {
    const line = `[${new Date().toLocaleTimeString()}] ${msg}`;
    logEl.textContent = `${line}\n${logEl.textContent}`.slice(0, 1800);
  }

  function resize() {
    const rect = canvas.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    canvas.width = Math.max(1, Math.floor(rect.width * dpr));
    canvas.height = Math.max(1, Math.floor(rect.height * dpr));
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    render();
  }

  function isoProject(gx, gy, w, h) {
    const tileW = Math.min(w / 38, 28);
    const tileH = tileW * 0.5;
    const originX = w * 0.5;
    const originY = h * 0.14;
    const sx = originX + (gx - gy) * tileW * 0.5;
    const sy = originY + (gx + gy) * tileH * 0.5;
    return { x: sx, y: sy, tileW, tileH };
  }

  function drawDiamond(cx, cy, tileW, tileH, fill, stroke) {
    ctx.beginPath();
    ctx.moveTo(cx, cy - tileH * 0.5);
    ctx.lineTo(cx + tileW * 0.5, cy);
    ctx.lineTo(cx, cy + tileH * 0.5);
    ctx.lineTo(cx - tileW * 0.5, cy);
    ctx.closePath();
    if (fill) {
      ctx.fillStyle = fill;
      ctx.fill();
    }
    if (stroke) {
      ctx.strokeStyle = stroke;
      ctx.lineWidth = 0.7;
      ctx.stroke();
    }
  }

  function isInternalWall(x, y) {
    if (x === 0 || x === 31 || y === 0 || y === 19) return true;
    if (y === 8 && x >= 1 && x <= 30 && x !== 5 && x !== 14 && x !== 22 && x !== 28) return true;
    if (y === 11 && x >= 1 && x <= 30 && x !== 6 && x !== 13 && x !== 21 && x !== 28) return true;
    if (y >= 2 && y <= 6 && (x === 9 || x === 19)) return true;
    if (y >= 13 && y <= 17 && (x === 8 || x === 17 || x === 25)) return true;
    return false;
  }

  function wardColorAt(x, y) {
    if (isInternalWall(x, y)) return "#273449";
    for (const w of WARDS) {
      if (x >= w.x0 && x <= w.x1 && y >= w.y0 && y <= w.y1) {
        return w.color;
      }
    }
    return "#121b29";
  }

  function acuityColor(acuity) {
    switch (acuity) {
      case "DECEASED": return "#6b7280";
      case "CRITICAL": return "#ef4444";
      case "URGENT": return "#f97316";
      case "WATCH": return "#facc15";
      default: return "#22c55e";
    }
  }

  function render() {
    const w = canvas.getBoundingClientRect().width;
    const h = canvas.getBoundingClientRect().height;
    ctx.clearRect(0, 0, w, h);

    const gridW = snapshot ? snapshot.grid_w : 32;
    const gridH = snapshot ? snapshot.grid_h : 20;

    for (let y = 0; y < gridH; y++) {
      for (let x = 0; x < gridW; x++) {
        const p = isoProject(x, y, w, h);
        drawDiamond(p.x, p.y, p.tileW, p.tileH, wardColorAt(x, y), "rgba(148,163,184,0.14)");
      }
    }

    ctx.font = "600 10px ui-sans-serif, system-ui, sans-serif";
    ctx.textAlign = "center";
    for (const ward of WARDS) {
      const cx = (ward.x0 + ward.x1) * 0.5;
      const cy = (ward.y0 + ward.y1) * 0.5;
      const p = isoProject(cx, cy, w, h);
      ctx.fillStyle = "rgba(226, 232, 240, 0.85)";
      ctx.fillText(ward.label, p.x, p.y - 6);
    }

    if (!snapshot) return;

    // Patients
    for (const pt of snapshot.patients) {
      if (pt.stage === "DISCHARGED") continue;
      const p = isoProject(pt.x, pt.y, w, h);
      ctx.beginPath();
      ctx.arc(p.x, p.y - 5, 4.5, 0, Math.PI * 2);
      ctx.fillStyle = acuityColor(pt.acuity);
      ctx.fill();
      ctx.strokeStyle = pt.bias_miss ? "#f43f5e" : "#0b111a";
      ctx.lineWidth = pt.bias_miss ? 2 : 1;
      ctx.stroke();
    }

    // Staff
    for (const st of snapshot.staff) {
      const p = isoProject(st.x, st.y, w, h);
      ctx.fillStyle = "#38bdf8";
      ctx.fillRect(p.x - 3.5, p.y - 12, 7, 10);
      ctx.strokeStyle = "#e0f2fe";
      ctx.lineWidth = 0.8;
      ctx.strokeRect(p.x - 3.5, p.y - 12, 7, 10);
    }
  }

  function updateHud() {
    if (!snapshot) return;
    const active = snapshot.patients.filter((p) => p.stage !== "DISCHARGED" && p.stage !== "DECEASED").length;
    const discharged = snapshot.patients.filter((p) => p.stage === "DISCHARGED").length;
    const critical = snapshot.patients.filter((p) => p.acuity === "CRITICAL" || p.stage === "DECEASED").length;
    hudStats.textContent = `t=${snapshot.sim_time_min.toFixed(0)}m | mode=${snapshot.autopilot ? "AUTOPILOT" : "HUMAN_FIFO"} | labQ=${snapshot.pending_lab} | biasMiss=${snapshot.automation_bias_misses}`;
    metricsPanel.innerHTML = [
      ["Total Arrivals", snapshot.patients.length],
      ["Active", active],
      ["Discharged", discharged],
      ["Critical / Deceased", critical],
      ["Pending Lab Slides", snapshot.pending_lab],
      ["Automation Bias Misses", snapshot.automation_bias_misses],
    ].map(([k, v]) => `<div class="stat-row"><span>${k}</span><strong>${v}</strong></div>`).join("");
  }

  async function api(path, options) {
    const res = await fetch(path, options);
    if (!res.ok) throw new Error(`${path}: HTTP ${res.status}`);
    return res.json();
  }

  async function refreshSnapshot() {
    snapshot = await api("/api/sim/snapshot");
    updateHud();
    render();
  }

  async function stepSim(ticks = 1) {
    snapshot = await api("/api/sim/step", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dt_min: 2.0, ticks }),
    });
    updateHud();
    render();
  }

  async function sendCmd(payload) {
    const data = await api("/api/sim/command", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(payload),
    });
    snapshot = data.snapshot;
    updateHud();
    render();
    appendLog(`${payload.action} -> ${JSON.stringify(data.command_result)}`);
  }

  async function classify(difficulty) {
    const data = await api("/api/ml/classify", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ difficulty, seed: Math.floor(Math.random() * 10000) }),
    });
    const flagged = data.samples.filter((s) => s.flagged_manual).length;
    const meanEnt = data.samples.reduce((a, b) => a + b.entropy, 0) / Math.max(1, data.samples.length);
    mlPanel.textContent = `diff=${difficulty} | n=${data.samples.length} | mean_entropy=${meanEnt.toFixed(3)} | flagged_manual=${flagged}`;
    appendLog(`ML classify (${difficulty}): mean_H=${meanEnt.toFixed(3)}, flagged=${flagged}`);
  }

  document.getElementById("btn-play").addEventListener("click", () => {
    playing = !playing;
    appendLog(playing ? "Simulation resumed" : "Simulation paused");
  });
  document.getElementById("btn-step").addEventListener("click", () => stepSim(1));
  document.getElementById("btn-autopilot").addEventListener("click", () => {
    sendCmd({ action: "toggle_autopilot", enabled: !(snapshot && snapshot.autopilot) });
  });
  document.getElementById("btn-surge").addEventListener("click", () => {
    sendCmd({ action: "trigger_surge", amplitude: 14.0, sigma: 25.0 });
  });
  document.getElementById("btn-skip").addEventListener("click", () => {
    sendCmd({ action: "skip_flagged_lab" });
  });
  document.getElementById("btn-review").addEventListener("click", () => {
    sendCmd({ action: "review_lab" });
  });
  document.getElementById("btn-bench").addEventListener("click", async () => {
    const r = await api("/api/sim/benchmark?seed=1337&duration_hours=6");
    appendLog(`Benchmark: AUTOPILOT=${r.autopilot.score} vs FIFO=${r.human_fifo.score} (delta=${r.score_delta})`);
  });
  document.getElementById("btn-reset").addEventListener("click", async () => {
    snapshot = await api("/api/sim/reset", { method: "POST" });
    updateHud();
    render();
    appendLog("Shift reset");
  });
  document.getElementById("btn-ml-clean").addEventListener("click", () => classify("clean"));
  document.getElementById("btn-ml-border").addEventListener("click", () => classify("borderline"));

  window.addEventListener("resize", resize);
  resize();
  refreshSnapshot().catch((err) => appendLog(`Init error: ${err.message}`));
  timer = setInterval(() => {
    if (playing) {
      stepSim(1).catch((err) => appendLog(`Step error: ${err.message}`));
    }
  }, 650);

  window.addEventListener("beforeunload", () => {
    if (timer) clearInterval(timer);
  });
})();
