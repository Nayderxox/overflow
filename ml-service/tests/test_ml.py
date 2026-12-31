"""Tests for Blood-Smear ML, MC Dropout uncertainty, selective automation bias, ctypes bridge, and FastAPI."""

from __future__ import annotations

import base64
import io
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image
import torch
from fastapi.testclient import TestClient

ML_DIR = Path(__file__).resolve().parents[1]
if str(ML_DIR) not in sys.path:
    sys.path.insert(0, str(ML_DIR))

from automation_bias import simulate_bias_curve
from bridge.core_ctypes import OverflowCoreClient
from dataset import CLASSES, generate_synthetic_dataset
from model import BloodSmearCNN, detect_device, mc_dropout_predict
from train import CHECKPOINT_PATH, METRICS_PATH, train_model
import server


def test_ml_trained_accuracy_calibration_and_entropy() -> None:
    if not CHECKPOINT_PATH.exists() or not METRICS_PATH.exists():
        metrics = train_model(seed=42)
    else:
        metrics = json.loads(METRICS_PATH.read_text(encoding="utf-8"))

    assert metrics["test_accuracy"] >= 0.85, f"Expected accuracy >= 0.85, got {metrics['test_accuracy']}"
    assert metrics["borderline_mean_entropy"] > metrics["clean_mean_entropy"], (
        "Borderline/blurry slides must have strictly higher mean entropy than clean slides"
    )
    assert metrics["ece_after"] <= metrics["ece_before"] + 0.01, (
        f"Temperature scaling should maintain/improve ECE: before={metrics['ece_before']}, after={metrics['ece_after']}"
    )

    device = detect_device()
    ckpt = torch.load(CHECKPOINT_PATH, map_location=device, weights_only=True)
    base_ch = int(ckpt.get("base_channels", 16))
    drop_p = float(ckpt.get("dropout_p", 0.25))
    model = BloodSmearCNN(num_classes=len(CLASSES), dropout_p=drop_p, base_channels=base_ch).to(device)
    model.load_state_dict(ckpt["state_dict"])

    x_clean, _ = generate_synthetic_dataset(n_per_class=10, seed=555, difficulty="clean")
    x_border, _ = generate_synthetic_dataset(n_per_class=10, seed=555, difficulty="borderline")
    p_clean = mc_dropout_predict(model, x_clean, device, temperature=float(ckpt["temperature"]), mc_passes=20)
    p_border = mc_dropout_predict(model, x_border, device, temperature=float(ckpt["temperature"]), mc_passes=20)

    assert float(np.mean(p_border.entropy)) > float(np.mean(p_clean.entropy))


def test_automation_bias_selective_prediction_monotonic() -> None:
    y_true = np.asarray([0, 1, 2, 3, 4, 5] * 10, dtype=np.int64)
    y_pred = y_true.copy()
    flagged = np.zeros(len(y_true), dtype=bool)
    # Inject real flagged critical false negatives and 1 unflagged baseline FN
    y_pred[5] = 0
    flagged[5] = False  # unflagged blast FN
    for idx in (11, 17, 23, 29, 35):
        y_pred[idx] = 0
        flagged[idx] = True  # flagged blast FN -> caught unless skipped under surge

    curve = simulate_bias_curve(y_true, y_pred, flagged_manual=flagged)
    missed = [row["expected_missed_critical"] for row in curve]
    assert curve[0]["unflagged_critical_fn"] == 1
    assert curve[0]["flagged_critical_fn"] == 5
    assert all(missed[i] <= missed[i + 1] for i in range(len(missed) - 1))
    assert missed[-1] > missed[0]


def test_ctypes_bridge_live() -> None:
    client = OverflowCoreClient(seed=2026, autopilot=True)
    try:
        for _ in range(15):
            client.step(2.0)
        snap = client.snapshot()
        assert snap["grid_w"] == 32
        assert snap["grid_h"] == 20
        assert isinstance(snap["patients"], list)
        assert isinstance(snap["staff"], list)
        bench = client.run_benchmark(seed=1337, duration_hours=6.0)
        assert bench["autopilot_won"] is True
    finally:
        client.close()


def test_fastapi_endpoints_including_image_screen() -> None:
    with TestClient(server.app) as client:
        health = client.get("/api/health")
        assert health.status_code == 200
        assert health.headers["x-content-type-options"] == "nosniff"
        assert health.headers["x-frame-options"] == "DENY"
        assert "content-security-policy" in health.headers

        snap = client.get("/api/sim/snapshot")
        assert snap.status_code == 200
        snap_body = snap.json()
        assert snap_body["grid_w"] == 32
        assert "congestion" in snap_body
        assert "lab_slides" in snap_body

        step_resp = client.post("/api/sim/step", json={"dt_min": 2.0, "ticks": 2})
        assert step_resp.status_code == 200

        cmd_resp = client.post("/api/sim/command", json={"action": "trigger_surge", "amplitude": 10.0})
        assert cmd_resp.status_code == 200
        assert cmd_resp.json()["command_result"]["ok"] is True

        # Interactive manual ward assignment validation
        bad_assign = client.post(
            "/api/sim/command", json={"action": "assign_patient", "patient_id": 9999, "ward": "AMU"}
        )
        assert bad_assign.status_code == 200
        assert bad_assign.json()["command_result"]["ok"] is False

        cls_resp = client.post("/api/ml/classify", json={"difficulty": "borderline", "seed": 123})
        assert cls_resp.status_code == 200
        assert len(cls_resp.json()["samples"]) == len(CLASSES) * 2
        assert cls_resp.json()["samples"][0]["thumbnail"].startswith("data:image/png;base64,")

        sample_resp = client.get("/api/ml/sample-slides?count=4")
        assert sample_resp.status_code == 200
        assert len(sample_resp.json()["slides"]) == 4

        # Base64 microscopy PNG upload screening + 2 MiB payload cap guard
        x_one, _ = generate_synthetic_dataset(n_per_class=1, seed=99, difficulty="clean")
        rgb = np.transpose((x_one[0] * 255.0).clip(0, 255).astype(np.uint8), (1, 2, 0))
        buf = io.BytesIO()
        Image.fromarray(rgb, mode="RGB").save(buf, format="PNG")
        b64 = base64.b64encode(buf.getvalue()).decode("ascii")
        img_resp = client.post("/api/ml/screen-image", json={"image_base64": b64, "mc_passes": 10})
        assert img_resp.status_code == 200
        body = img_resp.json()
        assert body["predicted"] in CLASSES
        assert len(body["probabilities"]) == len(CLASSES)

        oversized = client.post("/api/ml/screen-image", json={"image_base64": "A" * (2 * 1024 * 1024 + 10)})
        assert oversized.status_code == 413

        bias_resp = client.get("/api/ml/bias-curve")
        assert bias_resp.status_code == 200
        assert len(bias_resp.json()["curve"]) >= 4

        bm_resp = client.get("/api/ml/bloodmnist-report")
        assert bm_resp.status_code == 200
        bm = bm_resp.json()
        assert bm["test_accuracy"] >= 0.90
        assert bm["selective_accepted_accuracy"] > bm["test_accuracy"]
        assert bm["misclassified_mean_entropy"] > bm["correct_mean_entropy"]
        assert bm["val_ece_after"] < bm["val_ece_before"]
        assert len(bm["per_class_metrics"]) == 8
        assert len(bm["confusion_matrix"]) == 8
        assert len(bm["risk_coverage_curve"]) >= 6
