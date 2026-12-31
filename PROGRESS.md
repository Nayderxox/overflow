# Overflow — Milestone Progress

- [x] **M0:** Repo scaffold, `CMakeLists.txt` (C++20 + MSVC `/W4 /permissive-` + SQLite3 FetchContent 3.49.1), `sql/schema.sql`, `sql/analytics_queries.sql`, `.gitignore`, `.github/workflows/ci.yml`, SQLite smoke CTest.
- [x] **M1:** RK4 ODE integrator (`2.84e-11` exp decay, `6.30e-10` harmonic), 5-state PK/PD + NEWS2, NHPP Lewis-Shedler surge generator (`0.21%` mean err, `1.029` Fano).
- [x] **M2:** UCLH 32x20 topology, congestion-weighted A*, Kuhn-Munkres Hungarian solver (`1.42e-14` max err vs brute force), AutopilotPlanner + BenchmarkRunner (`219.74` vs `22.05`), SQLite event logger, `c_api.h/.cpp` + all 7 CTest suites green.
- [x] **M3:** `ml-service/.venv`, synthetic Blood-Smear generator + `DatasetAdapter`, PyTorch MC-Dropout CNN + Temperature Scaling + `train.py` (`acc=1.0`, `clean H=0.0119` vs `borderline H=0.858`), `automation_bias.py`, `pytest` (`4/4` green).
- [x] **M4:** `bridge/core_ctypes.py`, FastAPI `server.py`, playable isometric HTML5 Canvas viewer (`node --check` clean), thin UE5.5 C++ adapter (`unreal/`), `README.md`, `HANDOFF_TO_L7.md`.
