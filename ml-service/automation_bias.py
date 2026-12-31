"""Selective-prediction automation bias simulation grounded in real model errors & MC-Dropout flags."""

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
    flagged_manual: np.ndarray | None = None,
    queue_depths: list[int] | None = None,
    slope: float = 0.35,
    q0: float = 12.0,
    class_names: tuple[str, ...] = CLASSES,
    critical_classes: frozenset[str] = CRITICAL_CLASSES,
) -> list[dict]:
    """Compute exact expected missed critical diagnoses from model predictions and deferral flags.

    - Unflagged critical false negatives: missed at all queue depths (baseline AI miss).
    - Flagged critical false negatives: caught when reviewed manually, missed with P(skip | Q) under surge.
    Zero hardcoded floor constants.
    """
    if queue_depths is None:
        queue_depths = [0, 4, 8, 12, 16, 20, 28, 36]

    n = len(y_true)
    if flagged_manual is None:
        flagged = np.zeros(n, dtype=bool)
    else:
        flagged = np.asarray(flagged_manual, dtype=bool)

    critical_mask = np.asarray([class_names[int(idx)] in critical_classes for idx in y_true], dtype=bool)
    critical_total = int(np.sum(critical_mask))

    # Critical slide misclassified as a different class (including benign/wrong pathology)
    critical_fn = critical_mask & (y_pred != y_true)
    unflagged_critical_fn = int(np.sum(critical_fn & (~flagged)))
    flagged_critical_fn = int(np.sum(critical_fn & flagged))
    flagged_total = int(np.sum(flagged))

    curve: list[dict] = []
    for q in queue_depths:
        p_skip = skip_probability(float(q), slope=slope, q0=q0)
        expected_missed = unflagged_critical_fn + p_skip * flagged_critical_fn
        eff_sensitivity = 1.0 - (expected_missed / max(1, critical_total))
        reviewed_slides = flagged_total * (1.0 - p_skip)
        curve.append(
            {
                "queue_depth": q,
                "p_skip": round(p_skip, 4),
                "critical_total": critical_total,
                "unflagged_critical_fn": unflagged_critical_fn,
                "flagged_critical_fn": flagged_critical_fn,
                "expected_missed_critical": round(expected_missed, 4),
                "effective_sensitivity": round(eff_sensitivity, 4),
                "expected_manual_reviews": round(reviewed_slides, 2),
            }
        )
    return curve
