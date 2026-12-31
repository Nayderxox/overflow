"""Thread-safe FastAPI server bridging C++20 overflow_core simulation and Blood-Smear ML service."""

from __future__ import annotations

import base64
from contextlib import asynccontextmanager
import io
import json
import threading
from pathlib import Path
from typing import Any

from fastapi import FastAPI, HTTPException, Request, Response
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from PIL import Image
from pydantic import BaseModel

import numpy as np
import torch

from automation_bias import simulate_bias_curve
from bridge.core_ctypes import OverflowCoreClient
from dataset import (
    BLOODMNIST_CLASSES,
    CLASSES,
    BloodMNISTAdapter,
    generate_mixed_clinical_dataset,
    generate_synthetic_dataset,
)
from model import BloodSmearCNN, detect_device, mc_dropout_predict
from train import (
    BLOODMNIST_CHECKPOINT_PATH,
    BLOODMNIST_REPORT_PATH,
    CHECKPOINT_PATH,
    METRICS_PATH,
    train_model,
)

STATIC_DIR = Path(__file__).resolve().parent / "static"
MAX_IMAGE_BASE64_BYTES = 2 * 1024 * 1024  # 2 MiB upload guard
CSP_HEADER = (
    "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; "
    "img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'self'"
)

_sim_lock = threading.Lock()
_ml_lock = threading.Lock()
_sim_client: OverflowCoreClient | None = None
_ml_bundles: dict[str, dict[str, Any]] = {}


@asynccontextmanager
async def _lifespan(_app: FastAPI):
    try:
        yield
    finally:
        global _sim_client
        with _sim_lock:
            if _sim_client is not None:
                _sim_client.close()
                _sim_client = None


app = FastAPI(title="Overflow API", version="1.1.0", lifespan=_lifespan)


@app.middleware("http")
async def _security_headers(request: Request, call_next) -> Response:
    response = await call_next(request)
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["X-Frame-Options"] = "DENY"
    response.headers["Referrer-Policy"] = "no-referrer"
    response.headers["Content-Security-Policy"] = CSP_HEADER
    return response


def _get_sim_locked() -> OverflowCoreClient:
    """Must be called with _sim_lock held."""
    global _sim_client
    if _sim_client is None:
        _sim_client = OverflowCoreClient(seed=2026, autopilot=True)
        for _ in range(12):
            _sim_client.step(2.0)
    return _sim_client


def _load_bundle_locked(kind: str) -> dict[str, Any]:
    """Load synthetic or real BloodMNIST model checkpoint under _ml_lock."""
    if kind in _ml_bundles:
        return _ml_bundles[kind]

    device = detect_device()
    if kind == "bloodmnist" and BLOODMNIST_CHECKPOINT_PATH.exists():
        ckpt = torch.load(BLOODMNIST_CHECKPOINT_PATH, map_location=device, weights_only=True)
        classes = tuple(ckpt.get("classes", BLOODMNIST_CLASSES))
        base_ch = int(ckpt.get("base_channels", 24))
        drop_p = float(ckpt.get("dropout_p", 0.20))
        model = BloodSmearCNN(num_classes=len(classes), dropout_p=drop_p, base_channels=base_ch).to(device)
        model.load_state_dict(ckpt["state_dict"])
        bundle = {
            "kind": "bloodmnist",
            "model": model,
            "device": device,
            "temperature": float(ckpt["temperature"]),
            "classes": classes,
            "input_size": 28,
            "entropy_threshold": 0.45,
            "conf_threshold": 0.80,
        }
        _ml_bundles["bloodmnist"] = bundle
        return bundle

    if not CHECKPOINT_PATH.exists():
        train_model(epochs=20, seed=42)
    ckpt = torch.load(CHECKPOINT_PATH, map_location=device, weights_only=True)
    classes = tuple(ckpt.get("classes", CLASSES))
    base_ch = int(ckpt.get("base_channels", 16))
    drop_p = float(ckpt.get("dropout_p", 0.25))
    model = BloodSmearCNN(num_classes=len(classes), dropout_p=drop_p, base_channels=base_ch).to(device)
    model.load_state_dict(ckpt["state_dict"])
    bundle = {
        "kind": "synthetic",
        "model": model,
        "device": device,
        "temperature": float(ckpt["temperature"]),
        "classes": classes,
        "input_size": 64,
        "entropy_threshold": 0.35,
        "conf_threshold": 0.72,
    }
    _ml_bundles["synthetic"] = bundle
    return bundle


def get_ml(preferred: str = "synthetic") -> dict[str, Any]:
    with _ml_lock:
        if preferred == "auto":
            target = "bloodmnist" if BLOODMNIST_CHECKPOINT_PATH.exists() else "synthetic"
        elif preferred == "bloodmnist":
            if not BLOODMNIST_CHECKPOINT_PATH.exists():
                raise HTTPException(
                    status_code=404,
                    detail="BloodMNIST checkpoint not present on disk. Run `python ml-service/train.py --dataset bloodmnist`.",
                )
            target = "bloodmnist"
        else:
            target = "synthetic"
        return _load_bundle_locked(target)


def _array_to_png_data_uri(img_chw: np.ndarray, size: int = 64) -> str:
    rgb = np.transpose((img_chw * 255.0).clip(0, 255).astype(np.uint8), (1, 2, 0))
    pil = Image.fromarray(rgb, mode="RGB").resize((size, size), Image.Resampling.NEAREST)
    buf = io.BytesIO()
    pil.save(buf, format="PNG")
    return "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode("ascii")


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
    ward: str | None = None


class ClassifyRequest(BaseModel):
    difficulty: str = "clean"
    seed: int = 777


class ScreenImageRequest(BaseModel):
    image_base64: str
    mc_passes: int = 20
    model: str = "synthetic"


@app.get("/api/health")
def health() -> dict[str, Any]:
    return {
        "status": "ok",
        "service": "overflow-ml-and-sim",
        "version": "1.1.0",
        "bloodmnist_ready": BLOODMNIST_CHECKPOINT_PATH.exists(),
    }


@app.get("/api/sim/snapshot")
def sim_snapshot() -> dict[str, Any]:
    with _sim_lock:
        return _get_sim_locked().snapshot()


@app.post("/api/sim/step")
def sim_step(req: StepRequest) -> dict[str, Any]:
    with _sim_lock:
        sim = _get_sim_locked()
        dt = max(0.25, min(float(req.dt_min), 30.0))
        for _ in range(max(1, min(req.ticks, 30))):
            sim.step(dt)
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
    bundle = get_ml("synthetic")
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
                "thumbnail": _array_to_png_data_uri(x[i], size=48),
            }
        )
    return {"difficulty": diff, "samples": items}


@app.get("/api/ml/sample-slides")
def ml_sample_slides(seed: int = 42, count: int = 6) -> dict[str, Any]:
    """Return microscopy PNG thumbnails + live MC-Dropout predictions (real BloodMNIST if cached, else synthetic)."""
    k = max(1, min(count, 12))
    npz_path = Path(__file__).resolve().parent / "data" / "bloodmnist.npz"
    if BLOODMNIST_CHECKPOINT_PATH.exists() and npz_path.exists():
        bundle = get_ml("bloodmnist")
        x_test, y_test = BloodMNISTAdapter(download=False).load_split("test", seed=seed)
        rng = np.random.default_rng(seed)
        chosen = rng.choice(len(y_test), size=min(k, len(y_test)), replace=False)
        x_sel = x_test[chosen]
        y_sel = y_test[chosen]
        source = "BloodMNIST (real clinical held-out test slides)"
    else:
        bundle = get_ml("synthetic")
        x_all, y_all = generate_mixed_clinical_dataset(n_per_class=2, seed=seed)
        x_sel = x_all[:k]
        y_sel = y_all[:k]
        source = "Synthetic Wright-Giemsa slides (offline CI fallback)"

    classes = bundle["classes"]
    with _ml_lock:
        pred = mc_dropout_predict(
            bundle["model"],
            x_sel,
            bundle["device"],
            temperature=bundle["temperature"],
            mc_passes=16,
            entropy_threshold=bundle["entropy_threshold"],
            conf_threshold=bundle["conf_threshold"],
        )
    slides = []
    for i in range(len(y_sel)):
        slides.append(
            {
                "ground_truth": classes[int(y_sel[i])],
                "predicted": classes[int(pred.pred_idx[i])],
                "confidence": round(float(pred.confidence[i]), 4),
                "entropy": round(float(pred.entropy[i]), 4),
                "bald_mi": round(float(pred.bald_mi[i]), 4),
                "flagged_manual": bool(pred.flagged_manual[i]),
                "thumbnail": _array_to_png_data_uri(x_sel[i], size=56),
            }
        )
    return {"source": source, "model": bundle["kind"], "slides": slides}


@app.post("/api/ml/screen-image")
def ml_screen_image(req: ScreenImageRequest) -> dict[str, Any]:
    """Screen an uploaded base64-encoded PNG/JPEG microscopy tile via MC-Dropout CNN."""
    if len(req.image_base64) > MAX_IMAGE_BASE64_BYTES:
        raise HTTPException(status_code=413, detail="Image payload exceeds 2 MiB limit")

    bundle = get_ml(req.model if req.model in ("auto", "synthetic", "bloodmnist") else "synthetic")
    sz = int(bundle["input_size"])
    try:
        raw = base64.b64decode(req.image_base64, validate=True)
        img = Image.open(io.BytesIO(raw)).convert("RGB").resize((sz, sz))
    except Exception as exc:
        raise HTTPException(status_code=400, detail=f"Invalid base64 image: {exc}") from exc

    arr = np.asarray(img, dtype=np.float32) / 255.0
    x = np.transpose(arr, (2, 0, 1))[None, ...]
    passes = max(5, min(req.mc_passes, 50))
    classes = bundle["classes"]
    with _ml_lock:
        pred = mc_dropout_predict(
            bundle["model"],
            x,
            bundle["device"],
            temperature=bundle["temperature"],
            mc_passes=passes,
            entropy_threshold=bundle["entropy_threshold"],
            conf_threshold=bundle["conf_threshold"],
        )
    probs = {classes[c]: round(float(pred.probs[0, c]), 4) for c in range(len(classes))}
    return {
        "model": bundle["kind"],
        "predicted": classes[int(pred.pred_idx[0])],
        "probabilities": probs,
        "confidence": round(float(pred.confidence[0]), 4),
        "entropy": round(float(pred.entropy[0]), 4),
        "bald_mi": round(float(pred.bald_mi[0]), 4),
        "flagged_manual": bool(pred.flagged_manual[0]),
    }


@app.get("/api/ml/metrics")
def ml_metrics() -> dict[str, Any]:
    if not METRICS_PATH.exists():
        return train_model(epochs=20, seed=42)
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
    bundle = get_ml("synthetic")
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
