"""Thread-safe FastAPI server bridging C++20 overflow_core simulation and Blood-Smear ML service."""

from __future__ import annotations

import base64
import io
import json
import threading
from pathlib import Path
from typing import Any

from fastapi import FastAPI, HTTPException
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from PIL import Image
from pydantic import BaseModel

import numpy as np
import torch

from automation_bias import simulate_bias_curve
from bridge.core_ctypes import OverflowCoreClient
from dataset import CLASSES, generate_mixed_clinical_dataset, generate_synthetic_dataset
from model import BloodSmearCNN, detect_device, mc_dropout_predict
from train import BLOODMNIST_REPORT_PATH, CHECKPOINT_PATH, METRICS_PATH, train_model

STATIC_DIR = Path(__file__).resolve().parent / "static"

app = FastAPI(title="Overflow API", version="0.2.0")
_sim_lock = threading.Lock()
_ml_lock = threading.Lock()
_sim_client: OverflowCoreClient | None = None
_ml_bundle: dict[str, Any] | None = None


def _get_sim_locked() -> OverflowCoreClient:
    """Must be called with _sim_lock held."""
    global _sim_client
    if _sim_client is None:
        _sim_client = OverflowCoreClient(seed=2026, autopilot=True)
        for _ in range(12):
            _sim_client.step(2.0)
    return _sim_client


def get_ml() -> dict[str, Any]:
    global _ml_bundle
    with _ml_lock:
        if _ml_bundle is None:
            if not CHECKPOINT_PATH.exists():
                train_model(epochs=18, seed=42)
            device = detect_device()
            ckpt = torch.load(CHECKPOINT_PATH, map_location=device, weights_only=True)
            model = BloodSmearCNN(num_classes=len(CLASSES), dropout_p=0.25).to(device)
            model.load_state_dict(ckpt["state_dict"])
            _ml_bundle = {
                "model": model,
                "device": device,
                "temperature": float(ckpt["temperature"]),
            }
        return _ml_bundle


class StepRequest(BaseModel):
    dt_min: float = 2.0
    ticks: int = 1


class CommandRequest(BaseModel):
    action: str
    enabled: bool | None = None
    amplitude: float | None = None
    sigma: float | None = None
    patient_id: int | None = None
    dose_rate: float | None = None


class ClassifyRequest(BaseModel):
    difficulty: str = "clean"
    seed: int = 777


class ScreenImageRequest(BaseModel):
    image_base64: str
    mc_passes: int = 20


@app.get("/api/health")
def health() -> dict[str, Any]:
    return {"status": "ok", "service": "overflow-ml-and-sim"}


@app.get("/api/sim/snapshot")
def sim_snapshot() -> dict[str, Any]:
    with _sim_lock:
        return _get_sim_locked().snapshot()


@app.post("/api/sim/step")
def sim_step(req: StepRequest) -> dict[str, Any]:
    with _sim_lock:
        sim = _get_sim_locked()
        for _ in range(max(1, min(req.ticks, 30))):
            sim.step(req.dt_min)
        return sim.snapshot()


@app.post("/api/sim/command")
def sim_command(req: CommandRequest) -> dict[str, Any]:
    with _sim_lock:
        sim = _get_sim_locked()
        payload = {k: v for k, v in req.model_dump().items() if v is not None}
        resp = sim.command(payload)
        return {"command_result": resp, "snapshot": sim.snapshot()}


@app.post("/api/sim/reset")
def sim_reset() -> dict[str, Any]:
    global _sim_client
    with _sim_lock:
        if _sim_client is not None:
            _sim_client.close()
        _sim_client = OverflowCoreClient(seed=2026, autopilot=True)
        for _ in range(8):
            _sim_client.step(2.0)
        return _sim_client.snapshot()


@app.get("/api/sim/benchmark")
def sim_benchmark(seed: int = 1337, duration_hours: float = 6.0) -> dict[str, Any]:
    with _sim_lock:
        return _get_sim_locked().run_benchmark(seed=seed, duration_hours=duration_hours)


@app.post("/api/ml/classify")
def ml_classify(req: ClassifyRequest) -> dict[str, Any]:
    bundle = get_ml()
    diff = req.difficulty if req.difficulty in ("clean", "noisy", "borderline") else "clean"
    x, y = generate_synthetic_dataset(n_per_class=2, seed=req.seed, difficulty=diff)  # type: ignore[arg-type]
    with _ml_lock:
        pred = mc_dropout_predict(
            bundle["model"],
            x,
            bundle["device"],
            temperature=bundle["temperature"],
            mc_passes=20,
        )
    items = []
    for i in range(len(y)):
        items.append(
            {
                "ground_truth": CLASSES[int(y[i])],
                "predicted": CLASSES[int(pred.pred_idx[i])],
                "confidence": round(float(pred.confidence[i]), 4),
                "entropy": round(float(pred.entropy[i]), 4),
                "bald_mi": round(float(pred.bald_mi[i]), 4),
                "flagged_manual": bool(pred.flagged_manual[i]),
            }
        )
    return {"difficulty": diff, "samples": items}


@app.post("/api/ml/screen-image")
def ml_screen_image(req: ScreenImageRequest) -> dict[str, Any]:
    """Screen an uploaded base64-encoded PNG/JPEG microscopy tile via MC-Dropout CNN."""
    try:
        raw = base64.b64decode(req.image_base64, validate=True)
        img = Image.open(io.BytesIO(raw)).convert("RGB").resize((64, 64))
    except Exception as exc:
        raise HTTPException(status_code=400, detail=f"Invalid base64 image: {exc}") from exc

    arr = np.asarray(img, dtype=np.float32) / 255.0
    x = np.transpose(arr, (2, 0, 1))[None, ...]  # (1, 3, 64, 64)
    passes = max(5, min(req.mc_passes, 50))
    bundle = get_ml()
    with _ml_lock:
        pred = mc_dropout_predict(
            bundle["model"],
            x,
            bundle["device"],
            temperature=bundle["temperature"],
            mc_passes=passes,
        )
    probs = {CLASSES[c]: round(float(pred.probs[0, c]), 4) for c in range(len(CLASSES))}
    return {
        "predicted": CLASSES[int(pred.pred_idx[0])],
        "probabilities": probs,
        "confidence": round(float(pred.confidence[0]), 4),
        "entropy": round(float(pred.entropy[0]), 4),
        "bald_mi": round(float(pred.bald_mi[0]), 4),
        "flagged_manual": bool(pred.flagged_manual[0]),
    }


@app.get("/api/ml/metrics")
def ml_metrics() -> dict[str, Any]:
    if not METRICS_PATH.exists():
        return train_model(epochs=24, seed=42)
    return json.loads(METRICS_PATH.read_text(encoding="utf-8"))


@app.get("/api/ml/bloodmnist-report")
def ml_bloodmnist_report() -> dict[str, Any]:
    if not BLOODMNIST_REPORT_PATH.exists():
        raise HTTPException(
            status_code=404,
            detail="BloodMNIST benchmark report not generated yet. Run `python ml-service/train.py --dataset bloodmnist`.",
        )
    return json.loads(BLOODMNIST_REPORT_PATH.read_text(encoding="utf-8"))


@app.get("/api/ml/bias-curve")
def ml_bias_curve() -> dict[str, Any]:
    bundle = get_ml()
    x, y = generate_mixed_clinical_dataset(
        n_per_class=25, seed=2042, clean_ratio=0.35, noisy_ratio=0.35
    )
    with _ml_lock:
        pred = mc_dropout_predict(
            bundle["model"],
            x,
            bundle["device"],
            temperature=bundle["temperature"],
            mc_passes=16,
        )
    curve = simulate_bias_curve(y, pred.pred_idx, flagged_manual=pred.flagged_manual)
    return {"curve": curve}


if STATIC_DIR.exists():
    app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")


@app.get("/")
def root() -> Any:
    index_file = STATIC_DIR / "index.html"
    if index_file.exists():
        return FileResponse(str(index_file))
    return {"message": "Overflow API running"}
