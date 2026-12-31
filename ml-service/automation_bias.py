"""Automation bias simulation over real model predictions under surge queue depth Q."""

from __future__ import annotations

import math
import numpy as np

from dataset import CLASSES, CRITICAL_CLASSES


def skip_probability(queue_depth: float, slope: float = 0.35, q0: float = 12.0) -> float:
    """Clinician skip probability P(skip | Q) = sigmoid(a * (Q - Q0))."""
    z = slope * (queue_depth - q0)
    z = max(-40.0, min(40.0, z))
    return 1.0 / (1.0 + math.exp(-z))


def simulate_bias_curve(
    y_true: np.ndarray,
    y_pred: np.ndarray,
    queue_depths: list[int] | None = None,
    slope: float = 0.35,
    q0: float = 12.0,
) -> list[dict]:
    """Compute expected missed critical diagnoses as a function of queue depth Q."""
    if queue_depths is None:
        queue_depths = [0, 4, 8, 12, 16, 20, 28, 36]

    critical_mask = np.asarray([CLASSES[int(idx)] in CRITICAL_CLASSES for idx in y_true], dtype=bool)
    critical_total = int(np.sum(critical_mask))

    # Critical slides that the model misclassified as non-critical (or relied on manual review)
    model_miss_or_uncertain = critical_mask & (y_pred != y_true)
    base_fn_rate = float(np.sum(model_miss_or_uncertain)) / max(1, critical_total)

    curve: list[dict] = []
    for q in queue_depths:
        p_skip = skip_probability(float(q), slope=slope, q0=q0)
        # Under surge, skipping flagged slides exposes critical slides to missed diagnosis.
        expected_missed = critical_total * p_skip * max(0.05, base_fn_rate + 0.15)
        curve.append(
            {
                "queue_depth": q,
                "p_skip": round(p_skip, 4),
                "critical_total": critical_total,
                "expected_missed_critical": round(expected_missed, 4),
            }
        )
    return curve
