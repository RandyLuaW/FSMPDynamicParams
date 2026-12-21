# FSMPDynamicParams

Runtime bone & constraint parameter modifier for **Faster HDT-SMP (FSMP)** in *The Elder Scrolls V: Skyrim Special Edition / Anniversary Edition*.

Updates FSMP/Bullet parameters in place inside `hdt::PreStepEvent` **without calling `ReloadPhysicsFile` or rebuilding the physics system** — avoiding the jitter and full-body transient T-pose inherent to XML reloads and `smp reset`.

> **中文简介**：面向《上古卷轴 5》Faster HDT-SMP（FSMP）的独立附属 SKSE 插件。在 `hdt::PreStepEvent` 物理步进前原地热改单角色/单骨骼/单约束参数（重力因子、阻尼、刚度、限位、平衡点），无需触发 `ReloadPhysicsFile` 重建，从根源避免高频抖动与整身瞬时 T-pose。提供跨 DLL 纯 C ABI v1.0、通用多锚点 XML 插值器，以及可选的 SKSE Menu Framework 3 调试面板。

## Features

- **Zero-Reload In-Place Updates**: Modifies `SkyrimBone` (`gravity-factor`), `btRigidBody` (`linearDamping`, `angularDamping`), and `btGeneric6DofSpring2Constraint` (linear/angular limits, stiffness, damping, equilibrium) directly on FSMP's TBB worker thread before each step.
- **Standalone & Safe**: Does not replace `hdtsmp64.dll`. Matches known builds by exact SHA-256 (self-contained RFC 6234 SHA-256) first; for unknown/custom FSMP `3.0.6+` builds (e.g. older official releases or community forks), dynamically resolves MSVC RTTI vftables and runs a strictly read-only, SEH-guarded closed-loop self-check inside `PreStepEvent` (verifying `SkyrimBone` ↔ `btRigidBody` ↔ `Generic6DofConstraint` invariants with zero counterexamples) before enabling writes. Incompatible builds cleanly stay inactive (no-op).
- **Bundled Verified Profiles**: Ships 7 verified external JSON offset profiles — all 4 official FSMP 4.1.1 variants (`noavx`, `avx`, `avx2`, `avx512`) plus 3 FSMP Discontinuity Guard 4.1.1 variants (`avx`, `avx2`, `avx512`) — cross-verified via PDB + `dumpbin`.
- **Multi-Actor & Safe Lifecycle**: Tracks overrides, XML anchor weights, and saved original values per actor `FormID`. Never caches raw Bullet pointers across frames; matches constraints by unordered `(boneA, boneB)` pair to handle FSMP's internal body reordering; never flips `useLinearReferenceFrameA` at runtime.
- **Generic XML Anchor Interpolator**: Loads 2+ SMP XML anchor files, extracts only differing bone/constraint fields (log-lerp for stiffness, linear-lerp for others), and flags `useLinearReferenceFrameA` mismatches as warnings.
- **Public C ABI v1.0 (`include/IFsmpDynamicParams.h`)**: Pure POD structs with explicit `structSize` (C11 / C++23 compatible, safe across `/MT` DLL boundaries). Discoverable via exported `FDP_GetApiV1`, `FDP_MSG_API_V1` broadcast at `kPostPostLoad`, or `FDP_MSG_QUERY_API_V1` query.
- **Optional In-Game Panel**: Three-page SKSE Menu Framework 3 UI (`Probe & Inspector`, `Live Tweaker`, `Anchor Presets`). Runs headless when SMF is not installed.

## Requirements

- Skyrim SE `1.5.97` (verified in-game), AE `1.6.x` (experimental, unverified), or AE `1.7.x` (experimental, unverified)
- [SKSE64](https://skse.silverlock.org/) matching your game version
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [Faster HDT-SMP (FSMP)](https://www.nexusmods.com/skyrimspecialedition/mods/57339) **3.0.6 or newer** (`4.1.1` recommended; versions prior to `3.0.6` are **not** supported — see compatibility table below)
- Optional: [SKSE Menu Framework 3](https://www.nexusmods.com/skyrimspecialedition/mods/120352) for the in-game debug panel

## FSMP Version Compatibility

| FSMP Version / Build | Support Status | Match Path | Verification |
|---|---|---|---|
| **Official `4.1.1`** (`noavx` / `avx` / `avx2` / `avx512`) | Supported (recommended) | Exact SHA-256 JSON (4 bundled) | `avx512` verified in-game (SE `1.5.97`, `v1.0.0`); others offline PDB-verified |
| **FSMP Discontinuity Guard `4.1.1`** (`avx` / `avx2` / `avx512`) | Supported | Exact SHA-256 JSON (3 bundled) | `avx512` verified in-game via RTTI fallback (SE `1.5.97`, `v1.1.0`); others offline PDB-verified |
| **Official `3.0.6` – `4.0.1`** | Supported | Read-only RTTI fallback | `3.0.6`, `3.1.0`, `3.3.0`, `4.0.1` (16 DLLs) offline PDB-verified; not individually tested in-game |
| **Other `3.0.6+` forks / custom builds** | Supported if compatible | Read-only RTTI fallback | Requires `PluginInterface 2.x`, `Bullet 3.24.x`, unchanged core layout, and MSVC RTTI |
| **Older than `3.0.6`** (e.g. `3.0.0`, `3.0.2`, `3.0.4`) | **Not supported** | — | `SkyrimBone` `m_node`/`m_skeleton` shifted by `+0x40`; upgrade FSMP to `3.0.6+` (no legacy profile planned) |
| **`4.2.0-beta` / newer** | Unverified | — | Not targeted yet; ineligible if Bullet version or struct layout changes |

## C ABI Quick Start

Copy `include/IFsmpDynamicParams.h` (also included in the standalone Developer SDK archive) into your SKSE plugin and resolve `FDP_GetApiV1` after `kPostLoad`:

```cpp
#include "IFsmpDynamicParams.h"
#include <Windows.h>

const FdpApiV1* GetFdpApi() {
    if (auto* mod = GetModuleHandleA(FDP_DLL_NAME)) {
        if (auto* fn = reinterpret_cast<FdpGetApiV1Fn>(GetProcAddress(mod, FDP_EXPORT_GET_API))) {
            return fn();
        }
    }
    return nullptr;
}
```

Check `FdpStatusV1.ready` before applying `SetBoneOverride`, `SetConstraintOverride`, or `CreatePresetFromXmlFiles` + `SetActorPresetWeight`.

## Building

- Compiler: Visual Studio 2022 x64 (`cl.exe`), CMake >= 3.21, Ninja, static CRT (`/MT`)
- Dependencies: CommonLibSSE-NG and `spdlog` (set via `CMAKE_PREFIX_PATH`)
- Optional menu header: `include/SKSEMenuFramework.h` is **not** vendored in this repository (LGPL-2.1). Place the header from [SKSE-Menu-Framework-3](https://github.com/QTR-Modding/SKSE-Menu-Framework-3) into `include/` before building.
- Configure & build from a **Visual Studio 2022 x64 Native Tools Command Prompt**:
  ```powershell
  cmake -B build -S . -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_PREFIX_PATH="<CommonLibSSE-NG-install>;<spdlog-install>"
  cmake --build build -j
  ```
- FOMOD installer manifests live under `fomod/`; bundled offset profiles live under `dist/SKSE/Plugins/FSMPDynamicParams/offsets/`.

## Updating Offset Profiles for New FSMP Releases

When a new public stable FSMP release ships with `.pdb` files:

```powershell
python tools/extract_fsmp_offsets.py --batch-zip "FSMP-x.y.z.zip" --out-dir dist/SKSE/Plugins/FSMPDynamicParams/offsets
python tools/verify_fsmp_variants.py "FSMP-x.y.z.zip"
```

## License

FSMPDynamicParams is open-source software licensed under the **GNU General Public License v3.0 (`GPL-3.0-only`)**.

See [LICENSE](LICENSE) for the full verbatim license text, and [NOTICE.txt](NOTICE.txt) / [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) for third-party component licenses.
