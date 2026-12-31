"""Train BloodSmearCNN on synthetic or real BloodMNIST clinical slides, calibrate via Temperature Scaling, and evaluate."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
from sklearn.metrics import confusion_matrix, f1_score, precision_recall_fscore_support, roc_auc_score
import torch
import torch.nn.functional as F
from torch.utils.data import DataLoader, TensorDataset

from automation_bias import simulate_bias_curve
from dataset import (
    BLOODMNIST_CLASSES,
    BLOODMNIST_CRITICAL_CLASSES,
    CLASSES,
    BloodMNISTAdapter,
    SyntheticSmearAdapter,
    generate_synthetic_dataset,
)
from model import (
    BloodSmearCNN,
    TemperatureScaler,
    compute_ece,
    compute_reliability_bins,
    compute_risk_coverage_curve,
    detect_device,
    mc_dropout_predict,
)

BASE_DIR = Path(__file__).resolve().parent
ARTIFACTS_DIR = BASE_DIR / "artifacts"
BENCHMARKS_DIR = BASE_DIR / "benchmarks"
CHECKPOINT_PATH = ARTIFACTS_DIR / "blood_smear_cnn.pt"
METRICS_PATH = ARTIFACTS_DIR / "metrics.json"
BLOODMNIST_CHECKPOINT_PATH = ARTIFACTS_DIR / "bloodmnist_cnn.pt"
BLOODMNIST_REPORT_PATH = BENCHMARKS_DIR / "bloodmnist_eval.json"


def set_seed(seed: int = 42) -> None:
    np.random.seed(seed)
    torch.manual_seed(seed)
    if torch.cuda.is_available():
        torch.cuda.manual_seed_all(seed)


def _augment_microscopy_batch(bx: torch.Tensor) -> torch.Tensor:
    """Rotation/flip invariance augmentation appropriate for peripheral blood-smear cells."""
    if torch.rand(1).item() < 0.5:
        bx = torch.flip(bx, dims=[3])
    if torch.rand(1).item() < 0.5:
        bx = torch.flip(bx, dims=[2])
    k = int(torch.randint(0, 4, (1,)).item())
    if k > 0:
        bx = torch.rot90(bx, k=k, dims=[2, 3])
    return bx


def train_model(epochs: int = 24, seed: int = 42) -> dict:
    """Train default zero-download synthetic microscopy model (used for fast offline CI & local viewer)."""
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

    model = BloodSmearCNN(num_classes=len(CLASSES), dropout_p=0.25, base_channels=16).to(device)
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
            "base_channels": 16,
            "dropout_p": 0.25,
        },
        CHECKPOINT_PATH,
    )

    metrics = {
        "dataset": "synthetic_wright_giemsa",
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


def train_bloodmnist(epochs: int = 24, seed: int = 42) -> dict:
    """Train & clinically benchmark ResNet-Mini BloodSmearCNN on real BloodMNIST (17,092 hospital smears)."""
    set_seed(seed)
    device = detect_device()
    adapter = BloodMNISTAdapter()
    x_train, y_train = adapter.load_split("train", seed=seed)
    x_val, y_val = adapter.load_split("val", seed=seed)
    x_test, y_test = adapter.load_split("test", seed=seed)

    train_loader = DataLoader(
        TensorDataset(torch.from_numpy(x_train), torch.from_numpy(y_train)),
        batch_size=64,
        shuffle=True,
    )

    model = BloodSmearCNN(num_classes=len(BLOODMNIST_CLASSES), dropout_p=0.20, base_channels=24).to(device)
    optimizer = torch.optim.AdamW(model.parameters(), lr=1.8e-3, weight_decay=2.5e-4)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs)

    for _epoch in range(epochs):
        model.train()
        for bx, by in train_loader:
            bx = _augment_microscopy_batch(bx).to(device)
            by = by.to(device)
            optimizer.zero_grad()
            loss = F.cross_entropy(model(bx), by)
            loss.backward()
            optimizer.step()
        scheduler.step()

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
    rel_before = compute_reliability_bins(val_probs_before, y_val)
    rel_after = compute_reliability_bins(val_probs_after, y_val)

    # Batched MC-Dropout inference across all 3,421 held-out real clinical slides
    test_pred = mc_dropout_predict(
        model,
        x_test,
        device,
        temperature=temperature,
        mc_passes=20,
        entropy_threshold=0.45,
        conf_threshold=0.80,
    )
    correct_mask = test_pred.pred_idx == y_test
    test_acc = float(np.mean(correct_mask))
    macro_f1 = float(f1_score(y_test, test_pred.pred_idx, average="macro"))
    macro_auc = float(roc_auc_score(y_test, test_pred.probs, multi_class="ovr", average="macro"))

    prec, rec, f1_arr, supp = precision_recall_fscore_support(
        y_test, test_pred.pred_idx, labels=list(range(len(BLOODMNIST_CLASSES))), zero_division=0
    )
    per_class = [
        {
            "class": BLOODMNIST_CLASSES[i],
            "precision": round(float(prec[i]), 4),
            "recall": round(float(rec[i]), 4),
            "f1": round(float(f1_arr[i]), 4),
            "support": int(supp[i]),
        }
        for i in range(len(BLOODMNIST_CLASSES))
    ]
    cm = confusion_matrix(y_test, test_pred.pred_idx, labels=list(range(len(BLOODMNIST_CLASSES)))).tolist()
    risk_cov = compute_risk_coverage_curve(test_pred.pred_idx, y_test, test_pred.entropy)

    accepted_mask = ~test_pred.flagged_manual
    accepted_acc = float(np.mean(correct_mask[accepted_mask])) if np.any(accepted_mask) else test_acc
    flagged_rate = float(np.mean(test_pred.flagged_manual))
    correct_entropy = float(np.mean(test_pred.entropy[correct_mask]))
    error_entropy = float(np.mean(test_pred.entropy[~correct_mask])) if np.any(~correct_mask) else 0.0
    correct_bald = float(np.mean(test_pred.bald_mi[correct_mask]))
    error_bald = float(np.mean(test_pred.bald_mi[~correct_mask])) if np.any(~correct_mask) else 0.0

    bias_curve = simulate_bias_curve(
        y_test,
        test_pred.pred_idx,
        flagged_manual=test_pred.flagged_manual,
        class_names=BLOODMNIST_CLASSES,
        critical_classes=BLOODMNIST_CRITICAL_CLASSES,
    )

    ARTIFACTS_DIR.mkdir(parents=True, exist_ok=True)
    BENCHMARKS_DIR.mkdir(parents=True, exist_ok=True)
    torch.save(
        {
            "state_dict": model.state_dict(),
            "temperature": float(temperature),
            "classes": list(BLOODMNIST_CLASSES),
            "base_channels": 24,
            "dropout_p": 0.20,
        },
        BLOODMNIST_CHECKPOINT_PATH,
    )

    report = {
        "dataset": "BloodMNIST (Acevedo et al., Hospital Clinic of Barcelona)",
        "architecture": "ResNet-Mini BloodSmearCNN (GroupNorm + Dropout2d + MC Dropout T=20)",
        "splits": {"train": int(len(y_train)), "val": int(len(y_val)), "test": int(len(y_test))},
        "num_classes": len(BLOODMNIST_CLASSES),
        "classes": list(BLOODMNIST_CLASSES),
        "critical_classes": sorted(BLOODMNIST_CRITICAL_CLASSES),
        "device": str(device),
        "epochs": epochs,
        "seed": seed,
        "test_accuracy": round(test_acc, 4),
        "selective_accepted_accuracy": round(accepted_acc, 4),
        "selective_coverage": round(1.0 - flagged_rate, 4),
        "flagged_for_manual_review_rate": round(flagged_rate, 4),
        "macro_f1": round(macro_f1, 4),
        "macro_roc_auc_ovr": round(macro_auc, 4),
        "temperature": round(temperature, 4),
        "val_ece_before": round(ece_before, 4),
        "val_ece_after": round(ece_after, 4),
        "correct_mean_entropy": round(correct_entropy, 4),
        "misclassified_mean_entropy": round(error_entropy, 4),
        "correct_mean_bald_mi": round(correct_bald, 4),
        "misclassified_mean_bald_mi": round(error_bald, 4),
        "per_class_metrics": per_class,
        "confusion_matrix": cm,
        "val_reliability_before": rel_before,
        "val_reliability_after": rel_after,
        "risk_coverage_curve": risk_cov,
        "automation_bias_curve": bias_curve,
    }
    BLOODMNIST_REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Train Overflow Blood-Smear CNN")
    parser.add_argument("--dataset", choices=("synthetic", "bloodmnist"), default="synthetic")
    parser.add_argument("--epochs", type=int, default=None)
    parser.add_argument("--seed", type=int, default=42)
    args = parser.parse_args()

    if args.dataset == "bloodmnist":
        res = train_bloodmnist(epochs=args.epochs or 24, seed=args.seed)
    else:
        res = train_model(epochs=args.epochs or 24, seed=args.seed)
    print(json.dumps(res, indent=2))
