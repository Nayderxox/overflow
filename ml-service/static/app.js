(() => {
  "use strict";

  const canvas = document.getElementById("canvas");
  const ctx = canvas.getContext("2d");
  const hudStats = document.getElementById("hud-stats");
  const bedsPanel = document.getElementById("beds-panel");
  const metricsPanel = document.getElementById("metrics-panel");
  const patientInspector = document.getElementById("patient-inspector");
  const mlPanel = document.getElementById("ml-panel");
  const slideStrip = document.getElementById("slide-strip");
  const biasChart = document.getElementById("bias-chart");
  const logEl = document.getElementById("log");

  let snapshot = null;
  let playing = true;
  let selectedPatientId = null;
  let timer = null;

  const WARDS = [
    { name: "AE_TRIAGE", x0: 2, y0: 13, x1: 7, y1: 17, color: "#1c385c", label: "A&E Triage" },
    { name: "AE_RESUS", x0: 2, y0: 2, x1: 8, y1: 7, color: "#5e1e2e", label: "A&E Resus" },
    { name: "AMU", x0: 10, y0: 12, x1: 16, y1: 17, color: "#1a4a52", label: "AMU" },
    { name: "HAEMATOLOGY_WARD", x0: 11, y0: 2, x1: 18, y1: 7, color: "#43285c", label: "Haematology" },
    { name: "HAEMATOLOGY_LAB", x0: 19, y0: 12, x1: 24, y1: 17, color: "#5e4316", label: "Haem Lab" },
    { name: "ICU", x0: 21, y0: 2, x1: 28, y1: 7, color: "#611f1f", label: "ICU" },
    { name: "DISCHARGE", x0: 27, y0: 13, x1: 30, y1: 17, color: "#164e38", label: "Discharge" },
  ];

  function appendLog(msg) {
    const line = `[${new Date().toLocaleTimeString()}] ${msg}`;
    logEl.textContent = `${line}\n${logEl.textContent}`.slice(0, 2200);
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
    const tileW = Math.min(w / 37, 29);
    const tileH = tileW * 0.5;
    const originX = w * 0.5;
    const originY = h * 0.12;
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
      ctx.lineWidth = 0.65;
      ctx.stroke();
    }
  }

  function drawExtrudedWall(cx, cy, tileW, tileH, wallH) {
    const hw = tileW * 0.5;
    const hh = tileH * 0.5;
    // Left face
    ctx.beginPath();
    ctx.moveTo(cx - hw, cy);
    ctx.lineTo(cx, cy + hh);
    ctx.lineTo(cx, cy + hh - wallH);
    ctx.lineTo(cx - hw, cy - wallH);
    ctx.closePath();
    ctx.fillStyle = "#1e293b";
    ctx.fill();
    // Right face
    ctx.beginPath();
    ctx.moveTo(cx + hw, cy);
    ctx.lineTo(cx, cy + hh);
    ctx.lineTo(cx, cy + hh - wallH);
    ctx.lineTo(cx + hw, cy - wallH);
    ctx.closePath();
    ctx.fillStyle = "#0f172a";
    ctx.fill();
    // Top cap
    drawDiamond(cx, cy - wallH, tileW, tileH, "#334155", "rgba(148,163,184,0.28)");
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
    for (const w of WARDS) {
      if (x >= w.x0 && x <= w.x1 && y >= w.y0 && y <= w.y1) {
        return w.color;
      }
    }
    return "#121c2b";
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

    // Painter's order (back-to-front isometric draw) for true 2.5D depth
    for (let y = 0; y < gridH; y++) {
      for (let x = 0; x < gridW; x++) {
        const p = isoProject(x, y, w, h);
        if (isInternalWall(x, y)) {
          drawExtrudedWall(p.x, p.y, p.tileW, p.tileH, p.tileH * 0.95);
        } else {
          drawDiamond(p.x, p.y, p.tileW, p.tileH, wardColorAt(x, y), "rgba(148,163,184,0.13)");
        }
      }
    }

    ctx.font = "600 10px ui-sans-serif, system-ui, sans-serif";
    ctx.textAlign = "center";
    for (const ward of WARDS) {
      const cx = (ward.x0 + ward.x1) * 0.5;
      const cy = (ward.y0 + ward.y1) * 0.5;
      const p = isoProject(cx, cy, w, h);
      ctx.fillStyle = "rgba(226, 232, 240, 0.9)";
      ctx.fillText(ward.label, p.x, p.y - 8);
    }

    if (!snapshot) return;

    // Render live Factorio-style corridor congestion heatmap tiles
    if (Array.isArray(snapshot.congestion)) {
      for (const [cx, cy, cval] of snapshot.congestion) {
        const alpha = Math.min(0.55, 0.14 + cval * 0.09);
        const cp = isoProject(cx, cy, w, h);
        drawDiamond(
          cp.x,
          cp.y,
          cp.tileW,
          cp.tileH,
          cval >= 3.0 ? `rgba(239,68,68,${alpha.toFixed(2)})` : `rgba(245,158,11,${alpha.toFixed(2)})`,
          null
        );
      }
    }

    // Draw active A* staff routing paths
    ctx.save();
    ctx.setLineDash([4, 3]);
    ctx.lineWidth = 1.6;
    for (const st of snapshot.staff) {
      if (!st.path || st.path.length < 2) continue;
      ctx.beginPath();
      st.path.forEach(([px, py], idx) => {
        const sp = isoProject(px, py, w, h);
        if (idx === 0) ctx.moveTo(sp.x, sp.y - 2);
        else ctx.lineTo(sp.x, sp.y - 2);
      });
      ctx.strokeStyle = "rgba(56, 189, 248, 0.72)";
      ctx.stroke();
    }
    ctx.restore();

    // Patients
    for (const pt of snapshot.patients) {
      if (pt.stage === "DISCHARGED") continue;
      const p = isoProject(pt.x, pt.y, w, h);
      const isSelected = pt.id === selectedPatientId;
      ctx.beginPath();
      ctx.arc(p.x, p.y - 5, isSelected ? 6.5 : 4.8, 0, Math.PI * 2);
      ctx.fillStyle = acuityColor(pt.acuity);
      ctx.fill();
      ctx.strokeStyle = isSelected ? "#38bdf8" : (pt.bias_miss ? "#f43f5e" : "#0b111a");
      ctx.lineWidth = isSelected || pt.bias_miss ? 2.2 : 1;
      ctx.stroke();
    }

    // Staff (3D pill markers)
    for (const st of snapshot.staff) {
      const p = isoProject(st.x, st.y, w, h);
      ctx.fillStyle = "#38bdf8";
      ctx.fillRect(p.x - 3.5, p.y - 13, 7, 11);
      ctx.strokeStyle = "#e0f2fe";
      ctx.lineWidth = 0.9;
      ctx.strokeRect(p.x - 3.5, p.y - 13, 7, 11);
    }
  }

  function updatePatientInspector() {
    if (!snapshot || selectedPatientId == null) return;
    const pt = snapshot.patients.find((p) => p.id === selectedPatientId);
    if (!pt) return;
    const active = pt.stage !== "DISCHARGED" && pt.stage !== "DECEASED";
    patientInspector.innerHTML = `
      <div><strong>Patient #${pt.id}</strong> (${pt.pathology}) · ${pt.stage}</div>
      <div>NEWS2: <strong>${pt.news2}</strong> (${pt.acuity}) | Damage D: ${pt.d.toFixed(1)}</div>
      <div>SpO2: ${pt.spo2.toFixed(1)}% | HR: ${pt.hr.toFixed(0)} bpm | IV C1: ${(pt.c1 || 0).toFixed(2)} mg/L</div>
      ${
        active
          ? `<div style="margin-top:6px;"><button id="btn-bolus-sel" class="primary" style="width:100%">Administer IV Bolus (+0.24)</button></div>
             <div class="ward-transfer-grid">
               <button class="btn-xfer" data-ward="AE_RESUS">&rarr; Resus</button>
               <button class="btn-xfer" data-ward="AMU">&rarr; AMU</button>
               <button class="btn-xfer" data-ward="HAEMATOLOGY_WARD">&rarr; Haem</button>
               <button class="btn-xfer" data-ward="ICU">&rarr; ICU</button>
             </div>`
          : ""
      }`;
    const btn = document.getElementById("btn-bolus-sel");
    if (btn) {
      btn.addEventListener("click", () => {
        sendCmd({ action: "dose_patient", patient_id: pt.id, dose_rate: 0.24 });
      });
    }
    patientInspector.querySelectorAll(".btn-xfer").forEach((el) => {
      el.addEventListener("click", () => {
        sendCmd({ action: "assign_patient", patient_id: pt.id, ward: el.dataset.ward });
      });
    });
  }

  function updateHud() {
    if (!snapshot) return;
    const active = snapshot.patients.filter((p) => p.stage !== "DISCHARGED" && p.stage !== "DECEASED").length;
    const discharged = snapshot.patients.filter((p) => p.stage === "DISCHARGED").length;
    const critical = snapshot.patients.filter((p) => p.acuity === "CRITICAL" || p.stage === "DECEASED").length;
    hudStats.textContent = `t=${snapshot.sim_time_min.toFixed(0)}m | ${snapshot.autopilot ? "AUTOPILOT" : "HUMAN_FIFO"} | labQ=${snapshot.pending_lab} | biasMiss=${snapshot.automation_bias_misses}`;

    bedsPanel.innerHTML = (snapshot.wards || [])
      .map((w) => {
        const pct = Math.min(100, Math.round((w.occupied / Math.max(1, w.capacity)) * 100));
        const full = w.occupied >= w.capacity;
        return `<div class="bed-row">
          <div class="stat-row"><span>${w.name}</span><strong>${w.occupied}/${w.capacity}${full ? " FULL" : ""}</strong></div>
          <div class="bed-track"><div class="bed-fill ${full ? "full" : ""}" style="width:${pct}%"></div></div>
        </div>`;
      })
      .join("");

    metricsPanel.innerHTML = [
      ["Total Arrivals", snapshot.patients.length],
      ["Active Patients", active],
      ["Discharged", discharged],
      ["Critical / Deceased", critical],
      ["Pending Lab Slides", snapshot.pending_lab],
      ["Automation Bias Misses", snapshot.automation_bias_misses],
    ]
      .map(([k, v]) => `<div class="stat-row"><span>${k}</span><strong>${v}</strong></div>`)
      .join("");

    updatePatientInspector();
  }

  function renderBiasCurveSvg(curve) {
    if (!curve || !curve.length) return;
    const w = 320;
    const h = 115;
    const pad = 24;
    const maxQ = Math.max(1, ...curve.map((c) => c.queue_depth));
    const sx = (q) => pad + (q / maxQ) * (w - 2 * pad);
    const sy = (sens) => h - pad - Math.max(0, Math.min(1, sens)) * (h - 2 * pad);
    const pts = curve.map((c) => `${sx(c.queue_depth).toFixed(1)},${sy(c.effective_sensitivity).toFixed(1)}`).join(" ");
    const first = curve[0];
    const last = curve[curve.length - 1];
    biasChart.innerHTML = `<svg viewBox="0 0 ${w} ${h}">
      <line x1="${pad}" y1="${sy(0.95).toFixed(1)}" x2="${w - pad}" y2="${sy(0.95).toFixed(1)}" stroke="#1f2e45" stroke-dasharray="3 3"/>
      <polyline fill="none" stroke="#f59e0b" stroke-width="2.2" points="${pts}"/>
      <text x="${pad}" y="12" fill="#94a3b8" font-size="9.5">Surge Sensitivity: ${(first.effective_sensitivity * 100).toFixed(1)}% (Q=0) → ${(last.effective_sensitivity * 100).toFixed(1)}% (Q=${last.queue_depth})</text>
      <text x="${pad}" y="${h - 6}" fill="#64748b" font-size="9">Lab Queue Depth Q (Missed: ${first.expected_missed_critical.toFixed(1)} → ${last.expected_missed_critical.toFixed(1)}/${first.critical_total})</text>
    </svg>`;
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

  function renderSlideChips(samples) {
    slideStrip.innerHTML = samples
      .slice(0, 6)
      .map(
        (s) =>
          `<div class="slide-chip ${s.flagged_manual ? "flagged" : ""}">
            ${s.thumbnail ? `<img src="${s.thumbnail}" alt="${s.predicted}" />` : ""}
            <span>${s.predicted.slice(0, 10)}</span>
            <span>H=${s.entropy.toFixed(2)}${s.flagged_manual ? " ⚠" : ""}</span>
          </div>`
      )
      .join("");
  }

  async function classify(difficulty) {
    const data = await api("/api/ml/classify", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ difficulty, seed: Math.floor(Math.random() * 10000) }),
    });
    const flagged = data.samples.filter((s) => s.flagged_manual).length;
    const meanEnt = data.samples.reduce((a, b) => a + b.entropy, 0) / Math.max(1, data.samples.length);
    mlPanel.textContent = `diff=${difficulty} | n=${data.samples.length} | mean_H=${meanEnt.toFixed(3)} | flagged=${flagged}`;
    renderSlideChips(data.samples);
    appendLog(`ML classify (${difficulty}): mean_H=${meanEnt.toFixed(3)}, flagged=${flagged}`);
  }

  canvas.addEventListener("click", (ev) => {
    if (!snapshot) return;
    const rect = canvas.getBoundingClientRect();
    const mx = ev.clientX - rect.left;
    const my = ev.clientY - rect.top;
    let best = null;
    let bestDist = 18;
    for (const pt of snapshot.patients) {
      if (pt.stage === "DISCHARGED") continue;
      const p = isoProject(pt.x, pt.y, rect.width, rect.height);
      const d = Math.hypot(mx - p.x, my - (p.y - 5));
      if (d < bestDist) {
        bestDist = d;
        best = pt;
      }
    }
    if (best) {
      selectedPatientId = best.id;
      updatePatientInspector();
      render();
    }
  });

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
    appendLog(`Fair Benchmark: AUTOPILOT=${r.autopilot.score} vs FIFO=${r.human_fifo.score} (+${r.score_delta})`);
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
  api("/api/ml/bias-curve")
    .then((r) => renderBiasCurveSvg(r.curve))
    .catch((err) => appendLog(`Bias curve error: ${err.message}`));
  api("/api/ml/sample-slides?count=6")
    .then((r) => {
      mlPanel.textContent = `${r.model.toUpperCase()} · ${r.source}`;
      renderSlideChips(r.slides || []);
    })
    .catch((err) => appendLog(`Slide preview error: ${err.message}`));

  timer = setInterval(() => {
    if (playing) {
      stepSim(1).catch((err) => appendLog(`Step error: ${err.message}`));
    }
  }, 650);

  window.addEventListener("beforeunload", () => {
    if (timer) clearInterval(timer);
  });
})();
