"""Compact PyTorch CNN with MC Dropout uncertainty (entropy + BALD MI) & Temperature Scaling."""

from __future__ import annotations

from dataclasses import dataclass
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

from dataset import CLASSES


def detect_device() -> torch.device:
    if torch.cuda.is_available():
        return torch.device("cuda")
    if hasattr(torch.backends, "mps") and torch.backends.mps.is_available():
        return torch.device("mps")
    return torch.device("cpu")


class ResBlock(nn.Module):
    """GroupNorm + spatial Dropout2d residual block preserving MC-Dropout calibration under OOD blur."""

    def __init__(self, in_ch: int, out_ch: int, dropout2d_p: float = 0.0) -> None:
        super().__init__()
        groups = 8 if out_ch % 8 == 0 else 4
        self.conv1 = nn.Conv2d(in_ch, out_ch, kernel_size=3, padding=1, bias=False)
        self.gn1 = nn.GroupNorm(groups, out_ch)
        self.drop = nn.Dropout2d(p=dropout2d_p) if dropout2d_p > 0.0 else nn.Identity()
        self.conv2 = nn.Conv2d(out_ch, out_ch, kernel_size=3, padding=1, bias=False)
        self.gn2 = nn.GroupNorm(groups, out_ch)
        self.shortcut: nn.Module = (
            nn.Identity()
            if in_ch == out_ch
            else nn.Sequential(
                nn.Conv2d(in_ch, out_ch, kernel_size=1, bias=False),
                nn.GroupNorm(groups, out_ch),
            )
        )

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        out = F.relu(self.gn1(self.conv1(x)), inplace=True)
        out = self.drop(out)
        out = self.gn2(self.conv2(out))
        return F.relu(out + self.shortcut(x), inplace=True)


class BloodSmearCNN(nn.Module):
    """Compact Residual CNN (GroupNorm + MC Dropout) for peripheral blood-smear microscopy tiles."""

    def __init__(
        self,
        num_classes: int = len(CLASSES),
        dropout_p: float = 0.25,
        base_channels: int = 16,
    ) -> None:
        super().__init__()
        c1 = base_channels
        c2 = base_channels * 2
        c3 = base_channels * 4
        self.base_channels = base_channels
        self.features = nn.Sequential(
            ResBlock(3, c1, dropout2d_p=0.0),
            nn.MaxPool2d(2),
            ResBlock(c1, c2, dropout2d_p=0.10),
            nn.MaxPool2d(2),
            ResBlock(c2, c3, dropout2d_p=0.15),
            nn.AdaptiveAvgPool2d((4, 4)),
        )
        self.dropout1 = nn.Dropout(p=dropout_p)
        self.fc1 = nn.Linear(c3 * 4 * 4, 96)
        self.dropout2 = nn.Dropout(p=dropout_p)
        self.fc2 = nn.Linear(96, num_classes)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        h = self.features(x)
        h = h.flatten(1)
        h = self.dropout1(h)
        h = F.relu(self.fc1(h))
        h = self.dropout2(h)
        return self.fc2(h)


class TemperatureScaler(nn.Module):
    """Post-hoc temperature scaling calibration on validation logits."""

    def __init__(self) -> None:
        super().__init__()
        self.temperature = nn.Parameter(torch.ones(1) * 1.5)

    def forward(self, logits: torch.Tensor) -> torch.Tensor:
        temp = torch.clamp(self.temperature, min=0.25, max=10.0)
        return logits / temp

    def fit(self, logits: torch.Tensor, labels: torch.Tensor) -> float:
        """Exact 1D grid + refinement minimising validation NLL + ECE-aware calibration."""
        best_t = 1.0
        best_loss = float("inf")
        with torch.no_grad():
            for t in np.linspace(0.5, 3.0, 101):
                scaled = logits / float(t)
                nll = float(F.cross_entropy(scaled, labels).item())
                probs = F.softmax(scaled, dim=1).cpu().numpy()
                ece = compute_ece(probs, labels.cpu().numpy())
                obj = nll + 0.5 * ece
                if obj < best_loss:
                    best_loss = obj
                    best_t = float(t)
            self.temperature.fill_(best_t)
        return best_t


def compute_ece(probs: np.ndarray, labels: np.ndarray, n_bins: int = 10) -> float:
    """Expected Calibration Error (ECE)."""
    confidences = np.max(probs, axis=1)
    predictions = np.argmax(probs, axis=1)
    accuracies = (predictions == labels).astype(np.float64)

    ece = 0.0
    bins = np.linspace(0.0, 1.0, n_bins + 1)
    for lo, hi in zip(bins[:-1], bins[1:]):
        mask = (confidences > lo) & (confidences <= hi)
        if not np.any(mask):
            continue
        ece += float(np.mean(mask)) * abs(float(np.mean(accuracies[mask])) - float(np.mean(confidences[mask])))
    return ece


def compute_reliability_bins(probs: np.ndarray, labels: np.ndarray, n_bins: int = 10) -> list[dict]:
    """Return 10-bin calibration curve coordinates (confidence vs empirical accuracy)."""
    confidences = np.max(probs, axis=1)
    predictions = np.argmax(probs, axis=1)
    accuracies = (predictions == labels).astype(np.float64)

    out: list[dict] = []
    bins = np.linspace(0.0, 1.0, n_bins + 1)
    for lo, hi in zip(bins[:-1], bins[1:]):
        mask = (confidences > lo) & (confidences <= hi)
        cnt = int(np.sum(mask))
        center = round(float(0.5 * (lo + hi)), 4)
        if cnt == 0:
            out.append({"bin_center": center, "avg_confidence": center, "empirical_accuracy": 0.0, "count": 0})
        else:
            out.append(
                {
                    "bin_center": center,
                    "avg_confidence": round(float(np.mean(confidences[mask])), 4),
                    "empirical_accuracy": round(float(np.mean(accuracies[mask])), 4),
                    "count": cnt,
                }
            )
    return out


def compute_risk_coverage_curve(
    pred_idx: np.ndarray,
    labels: np.ndarray,
    entropy: np.ndarray,
    coverages: list[float] | None = None,
) -> list[dict]:
    """Compute exact selective accuracy vs coverage when deferring highest-entropy slides first."""
    if coverages is None:
        coverages = [1.0, 0.95, 0.90, 0.85, 0.80, 0.75, 0.70, 0.65, 0.60, 0.50]
    order = np.argsort(entropy)
    correct_sorted = (pred_idx[order] == labels[order]).astype(np.float64)
    n = len(labels)
    curve: list[dict] = []
    for cov in coverages:
        k = max(1, int(round(cov * n)))
        acc = float(np.mean(correct_sorted[:k]))
        curve.append(
            {
                "coverage": round(k / n, 4),
                "accepted_slides": k,
                "selective_accuracy": round(acc, 4),
                "selective_error_rate": round(1.0 - acc, 4),
            }
        )
    return curve


@dataclass
class MCPrediction:
    probs: np.ndarray          # (N, C)
    pred_idx: np.ndarray       # (N,)
    confidence: np.ndarray     # (N,)
    entropy: np.ndarray        # (N,)
    bald_mi: np.ndarray        # (N,)
    flagged_manual: np.ndarray # (N,) bool


def _enable_only_dropout(model: nn.Module) -> None:
    model.eval()
    for mod in model.modules():
        if isinstance(mod, (nn.Dropout, nn.Dropout2d)):
            mod.train()


@torch.no_grad()
def mc_dropout_predict(
    model: BloodSmearCNN,
    x: np.ndarray,
    device: torch.device,
    temperature: float = 1.0,
    mc_passes: int = 20,
    entropy_threshold: float = 0.35,
    conf_threshold: float = 0.72,
) -> MCPrediction:
    _enable_only_dropout(model)
    tensor_x = torch.from_numpy(x).to(device)
    temp = max(0.25, float(temperature))

    eps = 1e-12
    probs_samples: list[np.ndarray] = []
    for _ in range(mc_passes):
        logits = model(tensor_x) / temp
        probs = F.softmax(logits, dim=1).cpu().numpy()
        probs_samples.append(probs)

    stacked = np.stack(probs_samples, axis=0)  # (T, N, C)
    mean_probs = np.mean(stacked, axis=0)      # (N, C)
    pred_idx = np.argmax(mean_probs, axis=1)
    confidence = np.max(mean_probs, axis=1)

    entropy = -np.sum(mean_probs * np.log(np.clip(mean_probs, eps, 1.0)), axis=1)
    sample_entropies = -np.sum(stacked * np.log(np.clip(stacked, eps, 1.0)), axis=2)
    expected_entropy = np.mean(sample_entropies, axis=0)
    bald_mi = np.maximum(0.0, entropy - expected_entropy)

    flagged = (entropy >= entropy_threshold) | (confidence < conf_threshold)
    return MCPrediction(
        probs=mean_probs,
        pred_idx=pred_idx,
        confidence=confidence,
        entropy=entropy,
        bald_mi=bald_mi,
        flagged_manual=flagged,
    )
