"""Python ctypes bridge to the compiled C++20 overflow_core shared library."""

from __future__ import annotations

import ctypes
import json
import os
import platform
from pathlib import Path
from typing import Any


def _find_shared_lib() -> Path:
    override = os.environ.get("OVERFLOW_CORE_LIB")
    if override:
        return Path(override)

    repo_root = Path(__file__).resolve().parents[2]
    system = platform.system()
    if system == "Windows":
        candidates = [
            repo_root / "build" / "Release" / "overflow_core.dll",
            repo_root / "build" / "Debug" / "overflow_core.dll",
            repo_root / "build" / "overflow_core.dll",
        ]
    elif system == "Darwin":
        candidates = [
            repo_root / "build" / "liboverflow_core.dylib",
            repo_root / "build" / "Release" / "liboverflow_core.dylib",
        ]
    else:
        candidates = [
            repo_root / "build" / "liboverflow_core.so",
            repo_root / "build" / "Release" / "liboverflow_core.so",
        ]

    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(
        f"Could not find compiled overflow_core shared library. Searched: {[str(c) for c in candidates]}"
    )


class OverflowCoreClient:
    """Thin RAII-style wrapper over core/include/overflow/c_api.h."""

    def __init__(self, seed: int = 2026, autopilot: bool = True, lib_path: Path | None = None) -> None:
        resolved = lib_path or _find_shared_lib()
        self._lib = ctypes.CDLL(str(resolved))

        self._lib.overflow_create.argtypes = [ctypes.c_uint64, ctypes.c_int]
        self._lib.overflow_create.restype = ctypes.c_void_p

        self._lib.overflow_destroy.argtypes = [ctypes.c_void_p]
        self._lib.overflow_destroy.restype = None

        self._lib.overflow_step.argtypes = [ctypes.c_void_p, ctypes.c_double]
        self._lib.overflow_step.restype = None

        self._lib.overflow_set_autopilot.argtypes = [ctypes.c_void_p, ctypes.c_int]
        self._lib.overflow_set_autopilot.restype = None

        self._lib.overflow_trigger_surge.argtypes = [ctypes.c_void_p, ctypes.c_double, ctypes.c_double]
        self._lib.overflow_trigger_surge.restype = None

        self._lib.overflow_command_json.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        self._lib.overflow_command_json.restype = ctypes.c_char_p

        self._lib.overflow_snapshot_json.argtypes = [ctypes.c_void_p]
        self._lib.overflow_snapshot_json.restype = ctypes.c_char_p

        self._lib.overflow_run_benchmark_json.argtypes = [ctypes.c_uint64, ctypes.c_double]
        self._lib.overflow_run_benchmark_json.restype = ctypes.c_char_p

        self._handle = self._lib.overflow_create(seed, 1 if autopilot else 0)
        if not self._handle:
            raise RuntimeError("overflow_create returned null handle")

    def close(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.overflow_destroy(self._handle)
            self._handle = None

    def __del__(self) -> None:
        self.close()

    def step(self, dt_min: float = 2.0) -> None:
        self._lib.overflow_step(self._handle, float(dt_min))

    def set_autopilot(self, enabled: bool) -> None:
        self._lib.overflow_set_autopilot(self._handle, 1 if enabled else 0)

    def trigger_surge(self, amplitude_per_hr: float = 12.0, sigma_min: float = 30.0) -> None:
        self._lib.overflow_trigger_surge(self._handle, float(amplitude_per_hr), float(sigma_min))

    def command(self, payload: dict[str, Any]) -> dict[str, Any]:
        raw = json.dumps(payload).encode("utf-8")
        res = self._lib.overflow_command_json(self._handle, raw)
        return json.loads(res.decode("utf-8"))

    def snapshot(self) -> dict[str, Any]:
        res = self._lib.overflow_snapshot_json(self._handle)
        return json.loads(res.decode("utf-8"))

    def run_benchmark(self, seed: int = 1337, duration_hours: float = 6.0) -> dict[str, Any]:
        res = self._lib.overflow_run_benchmark_json(int(seed), float(duration_hours))
        return json.loads(res.decode("utf-8"))
