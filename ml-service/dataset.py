"""Deterministic 64x64 RGB Wright-Giemsa blood-smear generator & pluggable DatasetAdapter."""

from __future__ import annotations

from abc import ABC, abstractmethod
from typing import Literal

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

CLASSES: tuple[str, ...] = (
    "NORMAL_NORMOCYTE",
    "SICKLE_CELL",
    "SPHEROCYTE",
    "TARGET_CELL",
    "SCHISTOCYTE",
    "BLAST_CELL",
)
CLASS_TO_IDX: dict[str, int] = {name: i for i, name in enumerate(CLASSES)}
CRITICAL_CLASSES: frozenset[str] = frozenset({"SICKLE_CELL", "SCHISTOCYTE", "BLAST_CELL"})

Difficulty = Literal["clean", "noisy", "borderline"]


class DatasetAdapter(ABC):
    """Pluggable interface so real BloodMNIST / Raabin-WBC datasets drop in cleanly."""

    @abstractmethod
    def load_split(self, split: str, seed: int = 42) -> tuple[np.ndarray, np.ndarray]:
        """Return (images_float32_CHW_0_1, labels_int64)."""


def _render_single_slide(
    class_idx: int,
    rng: np.random.Generator,
    difficulty: Difficulty = "clean",
    size: int = 64,
) -> np.ndarray:
    """Synthesise a distinct Wright-Giemsa stained 64x64 microscopy tile."""
    # Pale lavender-pink plasma background
    bg_r = int(rng.integers(228, 244))
    bg_g = int(rng.integers(212, 228))
    bg_b = int(rng.integers(225, 242))
    img = Image.new("RGB", (size, size), (bg_r, bg_g, bg_b))
    draw = ImageDraw.Draw(img)

    # Background red blood cell ghosts for realism
    n_bg = int(rng.integers(2, 5))
    for _ in range(n_bg):
        bx = int(rng.integers(2, size - 14))
        by = int(rng.integers(2, size - 14))
        br = int(rng.integers(7, 11))
        draw.ellipse((bx, by, bx + br, by + br), fill=(216, 178, 190), outline=(196, 148, 165))

    cx = 32 + int(rng.integers(-4, 5))
    cy = 32 + int(rng.integers(-4, 5))
    r = int(rng.integers(14, 18))

    if class_idx == 0:  # NORMAL_NORMOCYTE: round pink RBC with soft central pallor
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(208, 112, 128), outline=(156, 68, 86), width=2)
        pr = max(5, r // 2)
        draw.ellipse((cx - pr, cy - pr, cx + pr, cy + pr), fill=(238, 200, 208))

    elif class_idx == 1:  # SICKLE_CELL: elongated crescent shape (deep crimson-violet)
        draw.polygon(
            [
                (cx - r - 4, cy + 4),
                (cx - 4, cy - r + 2),
                (cx + r + 5, cy - 2),
                (cx + 4, cy + 4),
                (cx - 4, cy + 0),
                (cx - r, cy + 12),
            ],
            fill=(165, 52, 82),
            outline=(110, 26, 52),
        )

    elif class_idx == 2:  # SPHEROCYTE: smaller, dense, hyperchromic sphere (no pallor)
        sr = int(r * 0.78)
        draw.ellipse((cx - sr, cy - sr, cx + sr, cy + sr), fill=(176, 48, 66), outline=(112, 22, 38), width=2)
        draw.ellipse((cx - sr + 4, cy - sr + 4, cx + sr - 4, cy + sr - 4), fill=(158, 38, 56))

    elif class_idx == 3:  # TARGET_CELL: codocyte bullseye ring
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(206, 122, 138), outline=(138, 56, 76), width=2)
        r2 = int(r * 0.65)
        draw.ellipse((cx - r2, cy - r2, cx + r2, cy + r2), fill=(236, 210, 218))
        r3 = int(r * 0.34)
        draw.ellipse((cx - r3, cy - r3, cx + r3, cy + r3), fill=(148, 44, 72))

    elif class_idx == 4:  # SCHISTOCYTE: sharp fragmented helmet triangle
        pts = [
            (cx - r, cy + r // 2),
            (cx - 3, cy - r),
            (cx + r, cy + r // 3),
            (cx + 2, cy + r // 2),
        ]
        draw.polygon(pts, fill=(142, 62, 108), outline=(88, 28, 66))
        # Second small fragment
        draw.polygon([(cx + 8, cy - 12), (cx + 18, cy - 10), (cx + 12, cy - 3)], fill=(154, 72, 114))

    elif class_idx == 5:  # BLAST_CELL: large immature WBC with deep purple nucleus + nucleoli
        br = int(r * 1.15)
        draw.ellipse((cx - br, cy - br, cx + br, cy + br), fill=(172, 166, 214), outline=(92, 66, 138), width=2)
        nr = int(br * 0.72)
        draw.ellipse((cx - nr, cy - nr, cx + nr, cy + nr), fill=(88, 38, 126), outline=(58, 20, 92), width=2)
        # Pale nucleoli spots
        draw.ellipse((cx - 5, cy - 4, cx + 0, cy + 1), fill=(148, 112, 178))
        draw.ellipse((cx + 2, cy + 1, cx + 6, cy + 5), fill=(148, 112, 178))

    if difficulty == "noisy":
        img = img.filter(ImageFilter.GaussianBlur(radius=float(rng.uniform(0.6, 1.3))))
    elif difficulty == "borderline":
        img = img.filter(ImageFilter.GaussianBlur(radius=float(rng.uniform(1.8, 3.0))))
        # Blend heavily toward neutral plasma wash so morphological features fade
        arr = np.asarray(img, dtype=np.float32)
        wash = np.full_like(arr, 215.0)
        arr = 0.42 * arr + 0.58 * wash
        arr += rng.normal(0.0, 22.0, size=arr.shape).astype(np.float32)
        arr = np.clip(arr, 0.0, 255.0).astype(np.uint8)
        return np.transpose(arr.astype(np.float32) / 255.0, (2, 0, 1))

    arr = np.asarray(img, dtype=np.float32)
    sigma = 4.0 if difficulty == "clean" else 14.0
    arr += rng.normal(0.0, sigma, size=arr.shape).astype(np.float32)
    arr = np.clip(arr, 0.0, 255.0)
    return np.transpose(arr / 255.0, (2, 0, 1))


def generate_synthetic_dataset(
    n_per_class: int = 80,
    seed: int = 42,
    difficulty: Difficulty = "clean",
) -> tuple[np.ndarray, np.ndarray]:
    rng = np.random.default_rng(seed)
    images: list[np.ndarray] = []
    labels: list[int] = []
    for cls_idx in range(len(CLASSES)):
        for _ in range(n_per_class):
            images.append(_render_single_slide(cls_idx, rng, difficulty=difficulty))
            labels.append(cls_idx)
    order = rng.permutation(len(labels))
    x = np.stack(images, axis=0)[order].astype(np.float32)
    y = np.asarray(labels, dtype=np.int64)[order]
    return x, y


class SyntheticSmearAdapter(DatasetAdapter):
    """Default zero-download deterministic adapter for CI and development."""

    def __init__(self, n_per_class_train: int = 90, n_per_class_val: int = 25, n_per_class_test: int = 30) -> None:
        self._counts = {
            "train": n_per_class_train,
            "val": n_per_class_val,
            "test": n_per_class_test,
        }

    def load_split(self, split: str, seed: int = 42) -> tuple[np.ndarray, np.ndarray]:
        if split not in self._counts:
            raise ValueError(f"Unknown split: {split}")
        offset = {"train": 0, "val": 1000, "test": 2000}[split]
        return generate_synthetic_dataset(
            n_per_class=self._counts[split],
            seed=seed + offset,
            difficulty="clean",
        )


# L7-HOOK: REAL_BLOODMNIST_DATASET
# Subclass DatasetAdapter to load real BloodMNIST / Raabin-WBC images on RTX 4060
# and resize/normalise them into float32 (N, 3, 64, 64) tensors in [0, 1].
class BloodMNISTAdapter(DatasetAdapter):
    """Placeholder adapter documenting the L7 drop-in seam for real datasets."""

    def load_split(self, split: str, seed: int = 42) -> tuple[np.ndarray, np.ndarray]:
        raise NotImplementedError(
            "Install medmnist or stage Raabin-WBC tiles and implement BloodMNISTAdapter.load_split()."
        )
