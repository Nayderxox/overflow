"""Train the BloodSmearCNN, calibrate via Temperature Scaling, and save artifacts."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import torch
import torch.nn.functional as F
from torch.utils.data import DataLoader, TensorDataset

from dataset import CLASSES, SyntheticSmearAdapter, generate_synthetic_dataset
from model import BloodSmearCNN, TemperatureScaler, compute_ece, detect_device, mc_dropout_predict

ARTIFACTS_DIR = Path(__file__).resolve().parent / "artifacts"
CHECKPOINT_PATH = ARTIFACTS_DIR / "blood_smear_cnn.pt"
METRICS_PATH = ARTIFACTS_DIR / "metrics.json"


def set_seed(seed: int = 42) -> None:
    np.random.seed(seed)
    torch.manual_seed(seed)
    if torch.cuda.is_available():
        torch.cuda.manual_seed_all(seed)


def train_model(epochs: int = 24, seed: int = 42) -> dict:
    set_seed(seed)
    device = detect_device()
    adapter = SyntheticSmearAdapter(n_per_class_train=180, n_per_class_val=50, n_per_class_test=50)

    x_train, y_train = adapter.load_split("train", seed=seed)
    x_val, y_val = adapter.load_split("val", seed=seed)
    x_test, y_test = adapter.load_split("test", seed=seed)

    train_loader = DataLoader(
        TensorDataset(torch.from_numpy(x_train), torch.from_numpy(y_train)),
        batch_size=32,
        shuffle=True,
    )

    model = BloodSmearCNN(num_classes=len(CLASSES), dropout_p=0.25).to(device)
    optimizer = torch.optim.AdamW(model.parameters(), lr=2.5e-3, weight_decay=1e-4)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs)

    for _epoch in range(epochs):
        model.train()
        for bx, by in train_loader:
            bx, by = bx.to(device), by.to(device)
            optimizer.zero_grad()
            loss = F.cross_entropy(model(bx), by)
            loss.backward()
            optimizer.step()
        scheduler.step()

    # Temperature scaling on mixed-difficulty validation split
    model.eval()
    with torch.no_grad():
        val_logits = model(torch.from_numpy(x_val).to(device))
        val_labels = torch.from_numpy(y_val).to(device)
        val_probs_before = F.softmax(val_logits, dim=1).cpu().numpy()

    scaler = TemperatureScaler().to(device)
    temperature = scaler.fit(val_logits, val_labels)
    with torch.no_grad():
        val_probs_after = F.softmax(val_logits / temperature, dim=1).cpu().numpy()

    ece_before = compute_ece(val_probs_before, y_val)
    ece_after = compute_ece(val_probs_after, y_val)

    # Evaluate MC Dropout on mixed clinical test split + clean vs borderline comparison
    test_pred = mc_dropout_predict(model, x_test, device, temperature=temperature, mc_passes=20)
    test_acc = float(np.mean(test_pred.pred_idx == y_test))

    x_clean, _y_clean = generate_synthetic_dataset(n_per_class=20, seed=seed + 8888, difficulty="clean")
    clean_pred = mc_dropout_predict(model, x_clean, device, temperature=temperature, mc_passes=20)

    x_border, _y_border = generate_synthetic_dataset(n_per_class=20, seed=seed + 9999, difficulty="borderline")
    border_pred = mc_dropout_predict(model, x_border, device, temperature=temperature, mc_passes=20)

    ARTIFACTS_DIR.mkdir(parents=True, exist_ok=True)
    torch.save(
        {
            "state_dict": model.state_dict(),
            "temperature": float(temperature),
            "classes": list(CLASSES),
        },
        CHECKPOINT_PATH,
    )

    metrics = {
        "device": str(device),
        "epochs": epochs,
        "seed": seed,
        "test_accuracy": round(test_acc, 4),
        "test_flagged_rate": round(float(np.mean(test_pred.flagged_manual)), 4),
        "temperature": round(temperature, 4),
        "ece_before": round(ece_before, 4),
        "ece_after": round(ece_after, 4),
        "clean_mean_entropy": round(float(np.mean(clean_pred.entropy)), 4),
        "borderline_mean_entropy": round(float(np.mean(border_pred.entropy)), 4),
        "clean_mean_bald_mi": round(float(np.mean(clean_pred.bald_mi)), 4),
        "borderline_mean_bald_mi": round(float(np.mean(border_pred.bald_mi)), 4),
    }
    METRICS_PATH.write_text(json.dumps(metrics, indent=2), encoding="utf-8")
    return metrics


if __name__ == "__main__":
    result = train_model()
    print(json.dumps(result, indent=2))
