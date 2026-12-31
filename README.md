# Overflow

[![CI](https://github.com/Nayderxox/overflow/actions/workflows/ci.yml/badge.svg)](https://github.com/Nayderxox/overflow/actions/workflows/ci.yml)
[![Release v1.1.0](https://img.shields.io/badge/release-v1.1.0-blue.svg)](CMakeLists.txt)
[![C++20](https://img.shields.io/badge/core-C%2B%2B20%20%2B%20SQLite3-00599C.svg)](CMakeLists.txt)
[![BloodMNIST Acc](https://img.shields.io/badge/BloodMNIST%20Acc-96.29%25%20(AUC%200.9981)-brightgreen.svg)](ml-service/benchmarks/bloodmnist_eval.json)
[![Unreal Engine 5.5](https://img.shields.io/badge/Unreal-UE5.5%20C%2B%2B%20Adapter-313131.svg)](unreal/README_UE5.md)

**UCL Hospital Logistics Strategy Game, NHS Physiology Simulator & Blood-Smear Microscopy ML Platform** — built with **C++20, Unreal Engine 5.5 (C++), Python 3.13 / PyTorch, and SQLite3**.

Overflow models real **UCL Hospital** ward-transfer and **Haematology Lab** bottlenecks as a Factorio / Oxygen Not Included–inspired isometric hospital logistics system: **Non-Homogeneous Poisson (NHPP)** A&E arrival surges, **RK4 differential-equation** patient deterioration & two-compartment drug kinetics mapped to **NHS NEWS2 (RCP 2017)**, an **$O(n^3)$ Kuhn-Munkres Hungarian + congestion-weighted A\*** AI autopilot benchmarking human play under **100% identical hospital physics**, interactive manual ward-transfer dispatch and corridor congestion heatmaps, a full **6-table SQLite3 shift event log**, and an uncertainty-aware **PyTorch ResNet-Mini MC-Dropout CNN** trained on **17,092 real clinical blood-smear microscopy images (`BloodMNIST`)** quantifying how skipping flagged manual reviews during a surge causes missed diagnoses.

---

## Measured Results & Visuals

![Overflow Fair 20-Seed Monte Carlo UCLH Hospital Benchmark](docs/assets/monte_carlo_benchmark.svg)

![Overflow Real Clinical BloodMNIST Evaluation](docs/assets/bloodmnist_clinical_eval.svg)

---

## Architecture

```mermaid
flowchart LR
    subgraph Core["core/ (Pure C++20 · Zero UE Headers · SQLite3 3.49.1)"]
        RK4["RK4 ODE Solver\n2-Compartment PK/PD\nHill E_max + Toxicity + RCP NEWS2"]
        NHPP["NHPP Lewis-Shedler\nDiurnal A&E + Surge Shocks"]
        GRID["UCLH 32x20 Floorplan\nBed Caps · Congestion Heatmap · A*"]
        HUNG["O(n^3) Hungarian Autopilot\nManual Transfer Dispatch · Fair Bench CLI"]
        SQL["SQLite3 WAL Event Log\n6 Tables + 3 Analytical Views"]
        CABI["c_api.h (OVERFLOW_CORE_API)\noverflow_core.lib / .dll / .so"]
    end

    subgraph ML["ml-service/ (Python 3.13 · PyTorch · FastAPI)"]
        DATA["DatasetAdapter\nBloodMNIST (17,092 real slides)\n+ Synthetic Offline CI Fallback"]
        CNN["ResNet-Mini BloodSmearCNN\nGroupNorm + Dropout2d · MC Dropout (T=20)\nTemperature Scaling · Risk-Coverage"]
        BIAS["Selective-Prediction Automation Bias\nSurge Queue Depth -> Missed Criticals"]
        API["Thread-Safe FastAPI + ctypes\nSecurity Headers · 2 MiB Guard · Lifespan"]
        UI["Playable 2.5D Isometric Canvas\nCongestion Heatmap · Manual Ward Transfer · Lab Slides"]
    end

    subgraph UE["unreal/ (Thin UE5.5 C++ Adapter)"]
        SUB["UOverflowSimSubsystem\nFixed-Step Tick + BP Delegates"]
        ACT["Isometric Camera Pawn\nInstanced Floor/Wall Grid + Entities"]
        HTTP["UOverflowMlHttpClient"]
    end

    RK4 --> CABI
    NHPP --> CABI
    GRID --> CABI
    HUNG --> CABI
    SQL --> CABI
    CABI -->|ctypes + Lock| API
    DATA --> CNN --> BIAS --> API --> UI
    CABI -->|static/shared lib| SUB --> ACT
    API <-->|HTTP JSON| HTTP
```

---

## Reproducible Benchmarks

### 1. Real Clinical Blood-Smear Microscopy (`BloodMNIST` — 17,092 Hospital Slides)
Evaluated on the official held-out **3,421-slide test split** of **BloodMNIST** (Acevedo et al., Hospital Clinic of Barcelona — 11,959 train / 1,712 val / 3,421 test across 8 peripheral blood cell types; full per-class metrics, 8×8 confusion matrix, 10-bin reliability diagram, and risk-coverage curve tracked in [`ml-service/benchmarks/bloodmnist_eval.json`](ml-service/benchmarks/bloodmnist_eval.json)):

| Metric | Measured Result | Notes |
| :--- | ---: | :--- |
| **Test Accuracy (all 3,421 slides)** | **96.29%** | ResNet-Mini (`GroupNorm + Dropout2d`), Macro F1 **`0.9593`**, **Macro OvR ROC-AUC `0.9981`** |
| **Selective Accuracy (deployed operating point)** | **99.38%** | **`85.47%` coverage** (`14.53%` deferred for haematologist review); **`99.92%`** at `70%` coverage |
| **Temperature Scaling Calibration (val ECE)** | **`0.0062` → `0.0026`** | **2.38× ECE reduction** ($T = 1.10$) |
| **MC-Dropout Predictive Entropy ($T=20$)** | **`0.1487` vs `0.8081`** | **`5.43×` higher** on misclassified vs correct real smears |
| **BALD Epistemic Mutual Information** | **`0.0244` vs `0.1162`** | **`4.76×` higher** on misclassified vs correct real smears |

#### Real Automation Bias Collapse During Surge (`890` Critical Erythroblast + Immature Granulocyte Slides)
MC Dropout flagged **54 of 65 (`83.1%`)** critical misclassifications for manual review (leaving `11` unflagged baseline AI misses). As lab queue depth $Q$ rises and clinicians skip flagged slides with $P(\text{skip} \mid Q) = \sigma(0.35(Q - 12))$:

| Lab Queue Depth $Q$ | Skip Rate $P(\text{skip} \mid Q)$ | Expected Missed Criticals (/890) | Effective Sensitivity |
| :---: | :---: | :---: | :---: |
| **0 (Quiet Lab)** | 1.5% | **11.8** | **98.67%** |
| **8 (Busy)** | 19.8% | 21.7 | 97.56% |
| **12 (Surge Threshold)** | 50.0% | 38.0 | 95.73% |
| **20 (Heavy Surge)** | 94.3% | 61.9 | 93.04% |
| **36 (Overflow)** | 99.98% | **65.0** *(5.5× jump)* | **92.70%** |

Reproduce clinical training & evaluation:
```powershell
ml-service\.venv\Scripts\python ml-service\train.py --dataset bloodmnist --epochs 24
```

### 2. Fair 20-Seed Monte Carlo UCLH Hospital Benchmark (100% Identical Physics)
Both `HUMAN_FIFO` and `AUTOPILOT` share **identical** handover times (`6m`), Haematology Lab turnaround (`18m`), IV therapeutic dosing (`1.0×`), discharge care duration (`42m`), and UCLH ward bed caps (`Resus=3`, `AMU=6`, `Haem=4`, `ICU=3`). `AUTOPILOT` wins strictly via $O(n^3)$ Hungarian dispatch, congestion-weighted A\*, dynamic overflow escalation, and acuity-prioritised lab queueing:

| Controller (`20 seeds × 8h`) | Composite Score (95% CI) | Discharged | Critical / Deceased | Mean Wait (min) | Mean Organ Damage |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `HUMAN_FIFO` | `93.33 ± 17.96` | `62.80 ± 3.55` | `28.25 ± 2.26` | `11.89 ± 2.56` | `26.76 ± 1.73` |
| **`AUTOPILOT` (Hungarian + A\*)** | **`182.90 ± 13.36`** | **`71.70 ± 3.66`** | **`19.30 ± 1.60`** | **`0.90 ± 0.17`** | **`20.11 ± 0.43`** |

- **Autopilot Win Rate:** **`20 / 20 (100.0%)`** · **Wait Time Cut:** `13.2×` (`11.89m` → `0.90m`) · **Critical/Deceased Cut:** `31.7%`
- **SQLite3 Analytics Verified:** `benchmark_runs=40`, `v_ward_bottlenecks=280`, `v_automation_bias_impact=40`, `v_human_vs_autopilot=20`

Reproduce:
```powershell
.\build\Release\overflow-bench.exe --seeds 20 --hours 8
```

### 3. Mathematical, Clinical & Adversarial Verification Oracles (`CTest 7/7 PASS`)
- **RK4 Integrator:** `dy/dt = -k·y` error `2.84e-11` (`< 1e-8`), harmonic oscillator error `6.30e-10` (`< 1e-6`), exact **RCP NEWS2 (2017)** boundary table (`0`, `2`, `8` → `CRITICAL`)
- **NHPP Lewis-Shedler Thinning:** 500 seeded 24h runs → `0.21%` mean relative error (`< 3%`), Fano factor `1.029` (`[0.85, 1.15]`)
- **Kuhn-Munkres Hungarian Solver:** 50 random `N×N` matrices (`N=1..7`) vs brute-force `std::next_permutation` → max error `1.42e-14`
- **Adversarial C ABI Hardening (`test_c_api`):** null handles, `NaN`/negative `dt_min`, malformed JSON, invalid ward assignments, and manual `assign_patient` dispatch verified zero-crash

---

## Quick Start

### 1. Build C++20 Core, Run 7 CTest Oracles & 20-Seed Benchmark
```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release
.\build\Release\overflow-bench.exe --seeds 20 --hours 8
```

### 2. Python ML Service & Playable 2.5D Isometric Viewer
```powershell
python -m venv ml-service\.venv
ml-service\.venv\Scripts\pip install --extra-index-url https://download.pytorch.org/whl/cpu -r ml-service\requirements.txt
ml-service\.venv\Scripts\python ml-service\train.py --dataset synthetic --epochs 20
ml-service\.venv\Scripts\pytest -v ml-service\tests
ml-service\.venv\Scripts\uvicorn server:app --app-dir ml-service --port 8000
```
Open `http://127.0.0.1:8000/` to play the live 2.5D extruded isometric UCLH floorplan: watch corridor congestion heatmaps form in real time, click any patient to inspect RK4 PK/PD vitals, administer IV boluses, dispatch manual ward transfers (`→ Resus / AMU / Haem / ICU`), toggle Autopilot, trigger surges, and inspect MC-Dropout blood-smear microscopy tiles.

### 3. Unreal Engine 5.5 Adapter
> **Honesty Note:** Unreal Engine 5 is not installed on the build host, so `unreal/` has not been compiled with UnrealBuildTool (UBT) yet. See [unreal/README_UE5.md](unreal/README_UE5.md) for exact UBT setup instructions linking `overflow_core` (`OVERFLOW_CORE_API`).
