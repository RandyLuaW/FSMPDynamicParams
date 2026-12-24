# FSMPDynamicParams Developer SDK (v1.2.0 / C ABI v1.0 + Papyrus API)

This SDK lets SKSE plugins and Papyrus scripts read and modify **Faster HDT-SMP (FSMP)** bone and constraint parameters at runtime **without calling `ReloadPhysicsFile` or rebuilding physics systems** across SE, AE, and Skyrim VR.

## Contents

- `include/IFsmpDynamicParams.h` — Self-contained C99/C11/C++11–23 pure C ABI header (`FdpApiV1`, `FDP_API_VERSION_1`).
- `scripts/source/FSMPDynamicParams.psc` — Native Papyrus API declaration (31 `Global Native` functions, registered across SE/AE/VR and hardened for OpenPapyrus / OpenPapyrus VR; compiled `.pex` ships inside the main FOMOD archive).
- `examples/minimal_client.cpp` — Minimal C++ integration example (discovery, status check, XML anchor preset, per-actor weight update, cleanup).
- `offsets/` — Verified FSMP 4.1.1 JSON offset profiles (4 official + 3 FSMP Discontinuity Guard) for reference.
- `licenses/` — License, notice, and third-party license texts.

## ABI & Threading Guarantees

- **Safe across `/MT` DLL boundaries**: All structs are pure POD with explicit `structSize` fields (always set `s.structSize = sizeof(s)` before calling). No STL containers, no exceptions, no cross-heap allocations.
- **Thread-safe**: Every function in `FdpApiV1` may be called from any thread after `kPostLoad`. Writes are queued via an atomic generation counter and applied on FSMP's TBB worker thread during the next `hdt::PreStepEvent`.
- **No raw pointer caching**: Targets are addressed by actor `FormID`, `boneName`, and unordered `(boneA, boneB)` constraint pairs. FSMPDynamicParams never caches raw Bullet pointers across frames.
- **Fail-safe on unknown FSMP builds**: Known `4.1.1` DLLs are matched by exact SHA-256 first. Starting in `v1.1.0`, unknown `hdtsmp64.dll` builds with compatible `PluginInterface` 2.x / Bullet 3.24.x (including official FSMP `3.0.6`–`4.0.1` and compatible forks) undergo dynamic MSVC RTTI resolution and a strictly read-only, SEH-guarded closed-loop self-check (`FDP_STATE_VERIFYING_FALLBACK = 6`) before `FdpStatusV1.ready` transitions to `1`. FSMP builds older than `3.0.6` are **not** supported (`SkyrimBone` offsets differ by `+0x40`). Any invariant violation moves the backend to `FDP_STATE_FALLBACK_FAILED = 7` (writes remain disabled; `ready == 0`). Existing callers only checking `st.ready != 0` remain 100% compatible without recompiling.

## Discovering `FdpApiV1`

Three discovery methods are supported (Method 1 is recommended because it avoids SKSE messaging load-order issues):

1. **Direct DLL export (`FDP_GetApiV1`)**:
   ```cpp
   if (auto* mod = GetModuleHandleA(FDP_DLL_NAME)) {
       if (auto* fn = reinterpret_cast<FdpGetApiV1Fn>(GetProcAddress(mod, FDP_EXPORT_GET_API))) {
           const FdpApiV1* api = fn();
           if (api && api->structSize >= sizeof(FdpApiV1) && api->apiVersion == FDP_API_VERSION_1) {
               // ready to use
           }
       }
   }
   ```
2. **SKSE Messaging broadcast**: Listen on `"FSMPDynamicParams"` for `FDP_MSG_API_V1` (`0x46445001`), dispatched at `kPostPostLoad` with `msg->data == const FdpApiV1*`.
3. **SKSE Messaging query**: Dispatch `FDP_MSG_QUERY_API_V1` (`0x46445000`) to `"FSMPDynamicParams"` with `const FdpApiV1* out = nullptr; data = &out; dataLen = sizeof(out);` after `kPostLoad`.

## Core Operations

- **Status**: `GetStatus(&status)` — inspect `ready`, `backendState`, `fsmpBase`, `ifaceVersion`, `bulletVersion`, `profileLabel`, and `fsmpSha256`.
- **Single-bone override**: `SetBoneOverride(formId, boneName, &params)` / `ClearBoneOverride(formId, boneName)`.
  - Fields (`FdpBoneFieldMask`): `FDP_BONE_GRAVITY`, `FDP_BONE_LIN_DAMP`, `FDP_BONE_ANG_DAMP`.
- **Single-constraint override**: `SetConstraintOverride(formId, boneA, boneB, &params)` / `ClearConstraintOverride(formId, boneA, boneB)`.
  - Pair matching is **unordered** (`(A, B)` matches `(B, A)`).
  - Fields (`FdpConstraintFieldMask`): linear/angular `LOWER`, `UPPER`, `STIFF`, `DAMP`, `EQ`.
- **Multi-anchor XML presets**:
  - `CreatePresetFromXmlFiles(paths, count, anchorPositions, &handle, &info)` — pass `count >= 2` SMP XML paths (relative to the Skyrim folder, e.g. `Data/SKSE/Plugins/hdtSkinnedMeshConfigs/...`, or absolute). Pass `NULL` for `anchorPositions` to space anchors uniformly in `[0, 1]`.
  - Only bones/constraints whose values differ across anchors are stored and written. Stiffness uses log-lerp; other fields use linear-lerp.
  - **`useLinearReferenceFrameA` caveat**: This flag changes the constraint reference frame and **cannot** be smoothly interpolated at runtime. FSMPDynamicParams never flips it; mismatches are reported in `FdpPresetInfoV1.refFrameMismatchCount` and logged as warnings. Keep all anchor XMLs consistent for best results.
  - `SetActorPresetWeight(formId, handle, t)` / `ClearActorPreset(formId, handle)` / `DestroyPreset(handle)`.
- **Cleanup & restore**:
  - Original values are backed up lazily on first write per `(actorFormId, bone/constraint)` and automatically discarded on `kPreLoadGame`.
  - `ClearActorAll(formId, 1)` clears all overrides for that actor and restores saved originals on the next `PreStepEvent`.
  - `RestoreAllOriginals()` clears and restores all actors.
- **Snapshots**: `RequestSnapshotCapture(dumpToLog)` followed (after at least one physics step) by `ReadBoneSnapshot` / `ReadConstraintSnapshot`.

## Return Codes (`FdpResult`)

- `FDP_OK` (`0`) — Success.
- `FDP_ERR_INVALID_ARG` (`-1`) — Null pointer, zero `FormID`, empty name, or empty `fieldMask`.
- `FDP_ERR_NOT_READY` (`-2`) — FSMP is not attached, is still running the fallback self-check, or is an unsupported build (e.g. FSMP older than `3.0.6`).
- `FDP_ERR_NOT_FOUND` (`-3`) — Target actor, override, preset handle, or snapshot entry not found.
- `FDP_ERR_IO` (`-4`) — Failed to open an anchor XML file.
- `FDP_ERR_PARSE` (`-5`) — Failed to parse an anchor XML file.
- `FDP_ERR_BAD_STRUCT_SIZE` (`-6`) — Caller forgot to set `structSize = sizeof(...)`.
- `FDP_ERR_INTERNAL` (`-7`) — Unexpected internal error.

## License

This SDK (including `IFsmpDynamicParams.h` and the example client) and `FSMPDynamicParams` are licensed under the **GNU General Public License v3.0 (`GPL-3.0-only`)**. See `licenses/LICENSE.txt` and `licenses/NOTICE.txt` for full terms and third-party notices.
