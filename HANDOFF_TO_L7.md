# HANDOFF_TO_L7 — Overflow

## 1. Host Verification Status (Today)
- **Toolchain verified:** Visual Studio 17 2022 (`MSVC 19.44.35230.0`), `CMake 4.5.2`, `Python 3.13.14`, `Node v26.15.1`, `Git 2.47.1`.
- **SQLite3 FetchContent:** `sqlite-amalgamation-3490100.zip` (`3.49.1`), compiled as `sqlite3_lib` with `/w` (no strict warnings applied to third-party C).
- **C++20 `core/`:** Compiled with `/W4 /permissive-`, `_CRT_SECURE_NO_WARNINGS`, `NOMINMAX`. Static library `overflow_core.lib` and shared library `overflow_core.dll` (import lib `overflow_core_shared_imp.lib`).
- **Unreal Engine 5.5 honesty note:** UE5 is **not** installed on this machine. UnrealBuildTool (UBT) was **never** executed, and `unreal/` has **not** been compiled with UBT. All simulation math lives in pure C++20 `core/`; `unreal/` is a thin C++ adapter over `core/include/overflow/c_api.h`.

## 2. Exact CTest Results (`7/7 PASSED` in `1.42 sec`)
| Test Suite | Key Verified Oracle Metrics | Status |
|---|---|---|
| `overflow_sqlite_smoke_tests` | SQLite `3.49.1`, prepared query `COUNT(*) = 1` | PASS (`0.19s`) |
| `overflow_rk4_physiology_tests` | `exp` decay err `2.84182e-11` (`< 1e-8`); harmonic oscillator err `6.2966e-10` (`< 1e-6`); untreated sepsis `D=100` (`NEWS2=19`, `DECEASED`); treated `D=30.2711`; overdose `C1=66.3796 > C_tox`, `D=100`; acute leukaemia timely `D=26.002` vs delayed `D=96.2438` | PASS (`0.08s`) |
| `overflow_nhpp_surge_tests` | 500 seeded 24h runs: analytical mean `118.56`, empirical mean `118.31` (`0.210573%` rel err `< 3%`), Fano factor `1.02866` (`[0.85, 1.15]`) | PASS (`0.14s`) |
| `overflow_grid_astar_tests` | U-obstacle detour (`cost=11`), unreachable target (`found=0`), congested corridor avoided (`free_cost=9`, `detour_cost=11`), UCLH `32x20` full connectivity | PASS (`0.08s`) |
| `overflow_hungarian_tests` | 50 seeded random `N x N` matrices (`N=1..7`) vs brute-force `std::next_permutation`: `max_err = 1.42109e-14` (`< 1e-9`) + rectangular `3x5` / `5x3` | PASS (`0.15s`) |
| `overflow_autopilot_sql_tests` | Seed `1337`, 6h shift: `AUTOPILOT` score `219.74` (`61` discharged, `8` critical) vs `HUMAN_FIFO` score `22.05` (`49` discharged, `34` critical), `score_delta = +197.70`; SQLite logged `2` benchmarks, `193` & `270` events | PASS (`0.21s`) |
| `overflow_c_api_tests` | Full `c_api.h` lifecycle + JSON command, snapshot, and benchmark round-trip | PASS (`0.08s`) |

## 3. Exact Python ML & Integration Results (`ml-service/`)
### Training Metrics (`train.py`, `seed=42`, `epochs=18`, `device=cpu`)
```json
{
  "device": "cpu",
  "epochs": 18,
  "seed": 42,
  "test_accuracy": 1.0,
  "temperature": 1.0485,
  "ece_before": 0.0,
  "ece_after": 0.0001,
  "clean_mean_entropy": 0.0119,
  "borderline_mean_entropy": 0.858,
  "clean_mean_bald_mi": 0.0035,
  "borderline_mean_bald_mi": 0.1724
}
```
### Pytest (`4/4 PASSED` in `6.72s`)
- `tests/test_ml.py::test_ml_trained_accuracy_and_entropy` — PASS
- `tests/test_ml.py::test_automation_bias_monotonic` — PASS
- `tests/test_ml.py::test_ctypes_bridge_live` — PASS (loaded real `build\Release\overflow_core.dll`)
- `tests/test_ml.py::test_fastapi_endpoints` — PASS

### Static JS Check
- `node --check ml-service/static/app.js` — **PASS**

## 4. Exact `L7-HOOK` Locations
- `core/include/overflow/physiology.hpp:26` — `// L7-HOOK: CLINICAL_PKPD_PARAMS`
- `core/src/physiology.cpp:12` — `// L7-HOOK: CLINICAL_PKPD_PARAMS`
- `ml-service/dataset.py:168` — `# L7-HOOK: REAL_BLOODMNIST_DATASET`
- `unreal/Source/Overflow/Overflow.Build.cs:25` — `// L7-HOOK: UE5_CORE_LINK`

## 5. Next Steps for L7 Engineer
1. **Clinical calibration:** Replace placeholder PK/PD constants in `core/src/physiology.cpp:12` against NHS/BNF sepsis, sickle crisis, and acute leukaemia curves.
2. **Real microscopy weights (RTX 4060):** Implement `BloodMNISTAdapter.load_split()` at `ml-service/dataset.py:168` using real BloodMNIST / Raabin-WBC tiles and re-run `train.py` (auto-selects `cuda` when available).
3. **UE5.5 Editor wiring:** Open `unreal/Overflow.uproject` in Unreal Engine 5.5, verify `Overflow.Build.cs:25` linkage against `build/Release/overflow_core_shared_imp.lib` (copy `overflow_core.dll` into `unreal/Binaries/Win64/`), and bind Blueprints/3D ward meshes to `UOverflowSimSubsystem` and `UOverflowMlHttpClient`.
