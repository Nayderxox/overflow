# Unreal Engine 5.5 Adapter (`unreal/`)

`unreal/` is a **thin rendering, camera, input, and HUD adapter** over the pure C++20 `core/` simulation library (`overflow_core`). Zero ODEs, pathfinding, Hungarian assignment, or SQLite logic is duplicated inside Unreal.

## Verified Architecture
- **`Overflow.Build.cs`**: Links against `build/Release/overflow_core_shared_imp.lib` (Win64), `build/liboverflow_core.so` (Linux), or `build/liboverflow_core.dylib` (macOS), defines `OVERFLOW_CORE_SHARED=1`, adds `core/include`, and stages the runtime shared library via `RuntimeDependencies`.
- **Zero Macro Collision:** `core/include/overflow/c_api.h` exports `OVERFLOW_CORE_API`, avoiding collision with UE5's module-generated `OVERFLOW_API`.
- **`UOverflowSimSubsystem` (`UGameInstanceSubsystem`)**: Owns `overflow_sim_handle*`, steps the fixed-timestep C++20 kernel (`AdvanceFixedStep`), and broadcasts `OnSnapshotUpdated(SnapshotJson)` to Blueprints/UMG.
- **`AOverflowIsometricCameraPawn`**: True isometric SpringArm (`-35.264°` pitch, `45°` yaw), zoom clamp, `PanCamera` (WASD), and `RotateCamera90` (Q/E).
- **`AOverflowHospitalGridActor`**: `UInstancedStaticMeshComponent` floor + wall renderer matching `HospitalGrid::make_uclh_default()` (`32×20` UCLH layout).
- **`UOverflowMlHttpClient`**: Async `FHttpModule` client talking to `http://127.0.0.1:8000` (`ml-service/server.py`).

## Opening in Unreal Engine 5.5
> **Status:** Not yet compiled with UnrealBuildTool (UBT) on the build host because UE5 is not installed locally. All simulation math is verified via CMake + CTest (`7/7 PASS`) and `overflow-bench`.

1. Build the C++20 shared core first from the repo root:
   ```powershell
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build --config Release --target overflow_core_shared
   ```
2. Right-click `unreal/Overflow.uproject` → **Generate Visual Studio project files** (UE 5.5), then open and build `OverflowEditor` (`Development Editor | Win64`).
3. Bind `UOverflowSimSubsystem::OnSnapshotUpdated` in a Level Blueprint or UMG HUD to update `AOverflowPatientActor` / `AOverflowStaffActor` transforms and ward bed meters.
