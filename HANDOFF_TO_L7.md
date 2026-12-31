# HANDOFF & L7 AUDIT LOG — Overflow

## 1. Host Verification Status (Post-L7 Pass)
- **Toolchain verified:** Visual Studio 17 2022 (`MSVC`), `CMake 4.5.2`, `Python 3.13.14`, `Node`, `Git`.
- **SQLite3 FetchContent:** `sqlite-amalgamation-3490100.zip` (`3.49.1`), compiled as `sqlite3_lib` with `/w` (zero warnings applied to third-party C).
- **C++20 `core/`:** Compiled cleanly with `/W4 /permissive-`, `_CRT_SECURE_NO_WARNINGS`, `NOMINMAX`. Exports `OVERFLOW_CORE_API` (eliminating UE5 `OVERFLOW_API` macro collision).
- **Unreal Engine 5.5 honesty note:** UE5 is **not** installed on this machine. UnrealBuildTool (UBT) was **never** executed, and `unreal/` has **not** been compiled with UBT. All simulation math lives in pure C++20 `core/`; `unreal/` is a thin C++ adapter over `core/include/overflow/c_api.h`.

## 2. L7 Audit Fixes Applied & Verified
1. **Removed All Rigged Benchmark Cheat Modifiers (`core/src/simulation.cpp`):** Eliminated all `autopilot_ ? ... : ...` physics advantages. Both `HUMAN_FIFO` and `AUTOPILOT` now run under **100% identical hospital physics** (`6.0` min staff handover, `18.0` min lab turnaround, `1.0x` therapeutic IV dosing, `42.0` min discharge care, identical UCLH ward bed capacities: `Resus=3`, `AMU=6`, `Haematology=4`, `ICU=3`). `AUTOPILOT` wins strictly via $O(n^3)$ Kuhn-Munkres Hungarian dispatch, congestion-weighted A\* routing, dynamic ward overflow, and clinical acuity lab queue prioritisation.
2. **Fixed `trigger_surge()` Baseline Double-Counting:** Incremental surge shocks now sample a shock-only NHPP process (`base_rate = 0`, `diurnal_amp = 0`), verified by zero-amplitude CTest.
3. **Full 6-Table SQLite Persistence & Views (`core/src/sql_logger.cpp`):** Embedded schema now creates and populates all 6 tables (`shifts`, `patients`, `shift_events`, `vitals_snapshots`, `lab_slides`, `benchmark_runs`) and all 3 analytical views (`v_ward_bottlenecks`, `v_automation_bias_impact`, `v_human_vs_autopilot`).
4. **Fixed UE5 Macro Collision (`core/include/overflow/c_api.h`):** Renamed C ABI export macro to `OVERFLOW_CORE_API` so it never collides with UE5's module-generated `OVERFLOW_API`.
5. **Thread-Safe FastAPI + Safe Weights + Real Image Endpoint (`ml-service/server.py`):** Guarded C++ `_sim_client` and `_ml_bundle` with `threading.Lock()`, switched `torch.load` to `weights_only=True`, and added `POST /api/ml/screen-image` (base64 PNG/JPEG).
6. **Morphology-Driven Blood-Smear ML + Real Selective-Prediction Automation Bias (`dataset.py`, `model.py`, `automation_bias.py`):** Unified Wright-Giemsa eosin-pink RBC staining + 90-degree rotation augmentation + `GroupNorm` + spatial `Dropout2d` + exact 1D NLL+ECE `TemperatureScaler`, and replaced hardcoded `+0.15` floor with true selective-prediction `unflagged_critical_fn + p_skip * flagged_critical_fn`.
7. **CI & Isometric Viewer Polish:** Pinned CPU PyTorch wheel index in `.github/workflows/ci.yml` and rendered internal UCLH partition walls matching `grid.cpp` in `ml-service/static/app.js`.

## 3. Exact Post-L7 CTest Results (`7/7 PASSED`)
| Test Suite | Key Verified Oracle Metrics | Status |
|---|---|---|
| `overflow_sqlite_smoke_tests` | SQLite `3.49.1`, prepared query `COUNT(*) = 1` | PASS |
| `overflow_rk4_physiology_tests` | `exp` decay err `2.84e-11` (`< 1e-8`); harmonic err `6.30e-10` (`< 1e-6`); sepsis/therapeutic/overdose/lab-delay oracles | PASS |
| `overflow_nhpp_surge_tests` | 500 seeded 24h runs: mean rel err `0.21%` (`< 3%`), Fano `1.029` (`[0.85, 1.15]`) | PASS |
| `overflow_grid_astar_tests` | U-obstacle detour, unreachable guard, congested corridor avoidance, UCLH `32x20` connectivity | PASS |
| `overflow_hungarian_tests` | 50 random `N x N` matrices (`N=1..7`) vs brute-force `std::next_permutation`: `max_err = 1.42e-14` | PASS |
| `overflow_autopilot_sql_tests` | **Fair physics:** Seed `1337` (`AUTOPILOT 176.26` vs `FIFO 88.93`, `67` vs `58` discharged, `1.25m` vs `9.22m` wait); Seed `42` (`163.80` vs `-3.06`, `63` vs `45` discharged, `0.82m` vs `21.01m` wait); all 6 SQL tables & 3 views populated (`bottlenecks=28, bias=4, vs=2`); zero-amplitude surge non-duplication | PASS |
| `overflow_c_api_tests` | Full `c_api.h` lifecycle + JSON command, snapshot, and benchmark round-trip | PASS |

## 4. Exact Post-L7 Python ML & Integration Results (`ml-service/`)
```json
{
  "device": "cpu",
  "epochs": 24,
  "seed": 42,
  "test_accuracy": 0.86,
  "test_flagged_rate": 0.4,
  "temperature": 0.675,
  "ece_before": 0.0356,
  "ece_after": 0.0097,
  "clean_mean_entropy": 0.2334,
  "borderline_mean_entropy": 0.4904,
  "clean_mean_bald_mi": 0.0638,
  "borderline_mean_bald_mi": 0.1674
}
```
- **Live Selective-Prediction Automation Bias Curve (75 critical slides, zero hardcoded floor):**
  - `Q = 0`: `4.19` expected missed (`4` unflagged + `13` flagged mostly reviewed) → **`94.41%` effective sensitivity**.
  - `Q = 36` (surge): `17.00` expected missed (`p_skip = 0.9998`) → **`77.34%` effective sensitivity**.
- **Pytest (`4/4 PASSED`)** + **`node --check ml-service/static/app.js` PASS**.

## 5. Remaining `L7-HOOK` Extension Points
- `core/include/overflow/physiology.hpp:26` & `core/src/physiology.cpp:12` — `// L7-HOOK: CLINICAL_PKPD_PARAMS`
- `ml-service/dataset.py` — `# L7-HOOK: REAL_BLOODMNIST_DATASET` (drop in real BloodMNIST / Raabin-WBC tiles on RTX 4060)
- `unreal/Source/Overflow/Overflow.Build.cs:25` — `// L7-HOOK: UE5_CORE_LINK`
