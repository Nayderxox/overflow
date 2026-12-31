# Overflow — UCLH Hospital Logistics, NHS Physiology & Blood-Smear ML

**Overflow** is a decoupled simulation, strategy, and diagnostic ML platform modelling University College Hospital (UCLH) emergency flow, two-compartment PK/PD physiology, acute haematology blood-smear bottlenecks, and clinician automation bias under surge.

```mermaid
flowchart LR
    subgraph Core["core/ (Pure C++20 + SQLite3)"]
        RK4["RK4 ODE & PK/PD + NEWS2"]
        NHPP["NHPP Lewis-Shedler Surges"]
        GRID["UCLH 32x20 Grid & A*"]
        HUNG["O(n^3) Hungarian Autopilot"]
        SQL["SQLite3 WAL Event Logger"]
        CABI["c_api.h / overflow_core.dll"]
    end

    subgraph ML["ml-service/ (Python 3.13 + PyTorch)"]
        GEN["Synthetic Wright-Giemsa Adapter"]
        CNN["BloodSmearCNN + MC Dropout (T=20)"]
        BIAS["Automation Bias Curve"]
        API["FastAPI server.py + ctypes"]
        UI["Isometric HTML5 Canvas Viewer"]
    end

    subgraph UE["unreal/ (Thin UE5.5 C++ Adapter)"]
        SUB["UOverflowSimSubsystem"]
        PAWN["Camera / Grid / Entity Actors"]
        HTTP["UOverflowMlHttpClient"]
    end

    RK4 --> CABI
    NHPP --> CABI
    GRID --> CABI
    HUNG --> CABI
    SQL --> CABI
    CABI -->|ctypes| API
    GEN --> CNN --> API
    BIAS --> API
    API --> UI
    CABI -->|static/import lib| SUB
    SUB --> PAWN
    API <-->|HTTP JSON| HTTP
```

## Verified Build & Test Commands

### 1. C++20 Core (`CMake` + `CTest`)
```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release
```

### 2. Python Blood-Smear ML & Live ctypes/FastAPI Tests
```powershell
python -m venv ml-service\.venv
ml-service\.venv\Scripts\pip install -r ml-service\requirements.txt
ml-service\.venv\Scripts\python ml-service\train.py
ml-service\.venv\Scripts\pytest -v ml-service\tests
```

### 3. Playable Isometric Debug Viewer
```powershell
ml-service\.venv\Scripts\uvicorn server:app --app-dir ml-service --reload --port 8000
```
Open `http://127.0.0.1:8000/`.

### 4. Unreal Engine 5.5 Adapter Note
> Unreal Engine 5 is **not** installed on the build host, so `unreal/` has **not** been compiled with UnrealBuildTool (UBT). It is a clean, thin UE5.5 C++ adapter over `core/include/overflow/c_api.h` with zero duplicated simulation math.

## Repository Layout
- `core/` — Pure C++20 static (`overflow_core`) and shared (`overflow_core_shared`) libraries + 7 CTest oracle suites.
- `sql/` — Relational SQLite3 schema (`schema.sql`) and analytical views (`analytics_queries.sql`).
- `ml-service/` — Isolated Python 3.13 ML service, `ctypes` bridge, FastAPI server, and zero-build HTML5 Canvas isometric viewer (`static/`).
- `unreal/` — Thin UE5.5 project & C++ actor/subsystem adapter.
- `HANDOFF_TO_L7.md` — Exact verification metrics, `// L7-HOOK` locations, and next steps for tuning/training/3D wiring.
