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

    # Shared Wright-Giemsa eosin-pink RBC palette with realistic stain jitter so the CNN learns
    # cell MORPHOLOGY rather than shortcutting on class-specific RGB hues.
    stain_r = int(rng.integers(190, 218))
    stain_g = int(rng.integers(96, 126))
    stain_b = int(rng.integers(114, 144))
    rbc_fill = (stain_r, stain_g, stain_b)
    rbc_edge = (max(0, stain_r - 42), max(0, stain_g - 38), max(0, stain_b - 36))
    pallor_fill = (min(255, stain_r + 30), min(255, stain_g + 84), min(255, stain_b + 72))

    if class_idx == 0:  # NORMAL_NORMOCYTE: round RBC with central pallor
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=rbc_fill, outline=rbc_edge, width=2)
        pr = max(5, int(r * float(rng.uniform(0.42, 0.54))))
        draw.ellipse((cx - pr, cy - pr, cx + pr, cy + pr), fill=pallor_fill)

    elif class_idx == 1:  # SICKLE_CELL: elongated crescent drepanocyte
        draw.polygon(
            [
                (cx - r - 4, cy + 4),
                (cx - 4, cy - r + 2),
                (cx + r + 5, cy - 2),
                (cx + 4, cy + 4),
                (cx - 4, cy + 0),
                (cx - r, cy + 12),
            ],
            fill=rbc_fill,
            outline=rbc_edge,
        )

    elif class_idx == 2:  # SPHEROCYTE: smaller, denser sphere with absent/minimal pallor
        sr = int(r * float(rng.uniform(0.74, 0.86)))
        dense_fill = (max(0, stain_r - 18), max(0, stain_g - 24), max(0, stain_b - 20))
        draw.ellipse((cx - sr, cy - sr, cx + sr, cy + sr), fill=dense_fill, outline=rbc_edge, width=2)

    elif class_idx == 3:  # TARGET_CELL: codocyte bullseye ring
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=rbc_fill, outline=rbc_edge, width=2)
        r2 = int(r * 0.65)
        draw.ellipse((cx - r2, cy - r2, cx + r2, cy + r2), fill=pallor_fill)
        r3 = int(r * 0.34)
        draw.ellipse((cx - r3, cy - r3, cx + r3, cy + r3), fill=rbc_edge)

    elif class_idx == 4:  # SCHISTOCYTE: fragmented helmet RBC triangle
        pts = [
            (cx - r, cy + r // 2),
            (cx - 3, cy - r),
            (cx + r, cy + r // 3),
            (cx + 2, cy + r // 2),
        ]
        draw.polygon(pts, fill=rbc_fill, outline=rbc_edge)
        draw.polygon([(cx + 8, cy - 12), (cx + 18, cy - 10), (cx + 12, cy - 3)], fill=rbc_fill)

    elif class_idx == 5:  # BLAST_CELL: large immature WBC with deep basophilic nucleus + nucleoli
        br = int(r * 1.12)
        draw.ellipse((cx - br, cy - br, cx + br, cy + br), fill=(176, 158, 206), outline=(102, 68, 138), width=2)
        nr = int(br * 0.72)
        draw.ellipse((cx - nr, cy - nr, cx + nr, cy + nr), fill=(96, 46, 132), outline=(64, 26, 96), width=2)
        draw.ellipse((cx - 5, cy - 4, cx + 0, cy + 1), fill=(154, 118, 182))
        draw.ellipse((cx + 2, cy + 1, cx + 6, cy + 5), fill=(154, 118, 182))

    # Random 90-degree orientation augmentation (microscopy slides are rotation-invariant)
    rot_k = int(rng.integers(0, 4))
    if rot_k > 0:
        img = img.rotate(rot_k * 90)

    if difficulty == "noisy":
        img = img.filter(ImageFilter.GaussianBlur(radius=float(rng.uniform(0.6, 1.1))))
    elif difficulty == "borderline":
        # Out-of-focus / heavy overlap ambiguity while preserving realistic Wright-Giemsa stain stats
        img = img.filter(ImageFilter.GaussianBlur(radius=float(rng.uniform(1.8, 2.8))))
        arr = np.asarray(img, dtype=np.float32)
        bg_mean = np.array([bg_r, bg_g, bg_b], dtype=np.float32).reshape(1, 1, 3)
        arr = 0.52 * arr + 0.48 * bg_mean
        arr += rng.normal(0.0, 22.0, size=arr.shape).astype(np.float32)
        arr = np.clip(arr, 0.0, 255.0)
        return np.transpose(arr / 255.0, (2, 0, 1))

    arr = np.asarray(img, dtype=np.float32)
    sigma = 5.0 if difficulty == "clean" else 13.0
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


def generate_mixed_clinical_dataset(
    n_per_class: int = 80,
    seed: int = 42,
    clean_ratio: float = 0.55,
    noisy_ratio: float = 0.30,
) -> tuple[np.ndarray, np.ndarray]:
    """Generate a realistic clinical mix of clean, noisy, and borderline microscopy slides."""
    rng = np.random.default_rng(seed)
    images: list[np.ndarray] = []
    labels: list[int] = []
    for cls_idx in range(len(CLASSES)):
        for _ in range(n_per_class):
            u = float(rng.random())
            if u < clean_ratio:
                diff: Difficulty = "clean"
            elif u < clean_ratio + noisy_ratio:
                diff = "noisy"
            else:
                diff = "borderline"
            images.append(_render_single_slide(cls_idx, rng, difficulty=diff))
            labels.append(cls_idx)
    order = rng.permutation(len(labels))
    x = np.stack(images, axis=0)[order].astype(np.float32)
    y = np.asarray(labels, dtype=np.int64)[order]
    return x, y


class SyntheticSmearAdapter(DatasetAdapter):
    """Default zero-download deterministic adapter producing mixed-difficulty clinical slides."""

    def __init__(self, n_per_class_train: int = 120, n_per_class_val: int = 40, n_per_class_test: int = 40) -> None:
        self._counts = {
            "train": n_per_class_train,
            "val": n_per_class_val,
            "test": n_per_class_test,
        }

    def load_split(self, split: str, seed: int = 42) -> tuple[np.ndarray, np.ndarray]:
        if split not in self._counts:
            raise ValueError(f"Unknown split: {split}")
        offset = {"train": 0, "val": 1000, "test": 2000}[split]
        # Train & calibrate on in-distribution clean + noisy smears; test includes borderline OOD smears
        if split in ("train", "val"):
            return generate_mixed_clinical_dataset(
                n_per_class=self._counts[split],
                seed=seed + offset,
                clean_ratio=0.65,
                noisy_ratio=0.35,
            )
        return generate_mixed_clinical_dataset(
            n_per_class=self._counts[split],
            seed=seed + offset,
            clean_ratio=0.55,
            noisy_ratio=0.30,
        )


BLOODMNIST_CLASSES: tuple[str, ...] = (
    "BASOPHIL",
    "EOSINOPHIL",
    "ERYTHROBLAST",
    "IMMATURE_GRANULOCYTE",
    "LYMPHOCYTE",
    "MONOCYTE",
    "NEUTROPHIL",
    "PLATELET",
)
BLOODMNIST_CRITICAL_CLASSES: frozenset[str] = frozenset(
    {"ERYTHROBLAST", "IMMATURE_GRANULOCYTE"}
)


class BloodMNISTAdapter(DatasetAdapter):
    """Real clinical peripheral blood-smear dataset adapter (Acevedo et al., 17,092 slides).

    Loads 28x28x3 RGB microscopy images from BloodMNIST (via `medmnist` or cached `bloodmnist.npz`)
    and returns float32 (N, 3, H, W) tensors normalised to [0, 1].
    """

    def __init__(self, root: str | None = None, download: bool = True) -> None:
        from pathlib import Path

        self._root = Path(root) if root else (Path(__file__).resolve().parent / "data")
        self._download = download

    def load_split(self, split: str, seed: int = 42) -> tuple[np.ndarray, np.ndarray]:
        if split not in ("train", "val", "test"):
            raise ValueError(f"Unknown split: {split}")
        npz_path = self._root / "bloodmnist.npz"
        if npz_path.exists():
            data = np.load(npz_path)
            imgs = data[f"{split}_images"]
            labels = data[f"{split}_labels"].reshape(-1)
        else:
            import medmnist

            self._root.mkdir(parents=True, exist_ok=True)
            ds = medmnist.BloodMNIST(split=split, download=self._download, root=str(self._root))
            imgs = ds.imgs
            labels = ds.labels.reshape(-1)

        x = np.transpose(imgs.astype(np.float32) / 255.0, (0, 3, 1, 2))
        y = labels.astype(np.int64)
        return x, y
