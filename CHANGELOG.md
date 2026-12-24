# Changelog — FSMPDynamicParams

## 1.2.0 — 2026-12-24

Adds dedicated Skyrim VR (`1.4.15.0`) runtime support and a cross-runtime native Papyrus API (`FSMPDynamicParams.pex` / `.psc`) while keeping C ABI v1.0 fully binary-compatible.

### Added
- **Skyrim VR `1.4.15.0` Build (`dll-vr`, Experimental)**: Dedicated VR-only DLL compiled against `CommonLibSSE-NG` with `ENABLE_SKYRIM_VR=ON` (and `SE`/`AE` off) plus the `NiAVObject::GetUserData()` / `SetUserData()` VR offset fix (`0x100` → `0x110`, matching `CommonLibSSE-NG` PR #101 / `alandtse/CommonLibVR`). Requires SKSEVR (`0.2.0.12`+) and VR Address Library (`version-1-4-15-0.csv`). Logs to `Documents\My Games\Skyrim VR\SKSE\FSMPDynamicParams.log`.
- **Native Papyrus API (SE / AE / VR)**: Added `src/Papyrus.h` / `src/Papyrus.cpp` registering 31 thread-safe (`callableFromTasklets=true`) `Global Native` functions on `FSMPDynamicParams` (`scripts/source/FSMPDynamicParams.psc`, compiled `scripts/FSMPDynamicParams.pex`). Covers status/version queries (`GetRuntimeFlavour`, `IsReady`, `GetBackendState`, `GetProfileLabel`), bone overrides (`SetBoneGravity`, `SetBoneDamping`, `SetBoneOverride`, `ClearBoneOverride`), constraint overrides (linear/angular stiffness, damping, limits, equilibrium, clear), multi-anchor XML presets (`CreatePresetFromXmlFiles`, `CreatePresetUniform`, `DestroyPreset`, `SetActorPresetWeight`, `ClearActorPreset`), restore (`ClearActorAll`, `RestoreAllOriginals`), and snapshots (`RequestSnapshotCapture`, `GetLastSnapshotSeq`, `ReadBoneSnapshot`).
- **OpenPapyrus / OpenPapyrus VR Compatibility Hardening**:
  - Unified `_writeState` and pending restore flags under a single `_writeMutex` lock in `ProbeBackend::ProcessEvent` and detached restore-original maps before iterating in `ApplyWritesOnWorker`, so back-to-back restore + new override calls inside the same OpenPapyrus `Update` window restore untouched fields/bones, apply the new override without a 1-frame snap-back, and preserve fresh original backups.
  - Capped `CreatePresetFromXmlFiles` to 64 anchor XML paths in Papyrus (guarding against OpenPapyrus's 65,536-element dynamic array limit).
  - Published snapshot `_captureSeq` with release semantics after `_latestSnap` is committed and exposed `GetLastSnapshotSeq()` so scripts can poll safely across back-to-back calls.
  - Added VR / non-VR runtime mismatch guard (`SKSE::stl::report_and_fail`) in `SKSEPluginLoad` and diagnostic detection of `OpenPapyrusVR.dll` / `OpenPapyrus.dll` at `kPostLoad`.
- **Build & Packaging**: Extended the multi-runtime build/packaging pipeline and `fomod/ModuleConfig.xml` to build, scrub, audit, and package 4 runtimes (`dll-se-only`, `dll-dual`, `dll-vr`, `dll-17exp`) with format-5 and VR Address Library marker isolation checks, plus bundled `.pex` / `.psc` (and `.psc` in the Developer SDK).

### Changed
- Bumped plugin metadata (`SKSEPluginInfo`) and runtime banner from `1.1.0` to `1.2.0`.

## 1.1.0 — 2026-12-21

Adds verified compatibility for non-standard / forked FSMP 4.1.1 `hdtsmp64.dll` builds while preserving strict "never write blindly" safety and full C ABI v1.0 binary compatibility.

### Added
- **Verified RTTI Fallback (`kVerifyingFallback` / `kFallbackFailed`)**: When an `hdtsmp64.dll` SHA-256 is not in `offsets/*.json`, `v1.1.0` verifies `PluginInterface` 2.x / Bullet 3.24.x, dynamically resolves MSVC x64 RTTI vftables (`hdt::SkyrimBone`, `btRigidBody`, `hdt::Generic6DofConstraint` subobject, and `btGeneric6DofSpring2Constraint`), and attaches a strictly read-only, SEH-guarded probe in `hdt::PreStepEvent`. Writes are enabled only after all sampled objects pass bidirectional closure (`SkyrimBone` + `offBoneRigidBody` == `btRigidBody`, `constraint` `rbA`/`rbB` == owning `btRigidBody`), type/RTTI, ASCII name, skeleton `NiNode`, and parameter invariant checks with zero counterexamples. Any violation permanently disables writes.
- **FSMP Discontinuity Guard 4.1.1 Exact Profiles**: Added 3 PDB + `dumpbin` cross-verified JSON offset profiles (`avx`, `avx2`, `avx512`, 7 bundled profiles total).
- **Renamed-DLL Discovery**: Resolves the owning FSMP module from `PluginInterface*` vftable address via `GetModuleHandleExA` if `hdtsmp64.dll` was renamed or another module answered the `hdtsmp64` SKSE message.
- **Enhanced Diagnostics**: Logs `FileVersion`, exported `SKSEPlugin_Version`, CodeView `RSDS` PDB basename + GUID:age (never full build path), and RTTI scan summary; surfaced in the SMF `Probe & Inspector` page alongside a `[Verified RTTI Fallback]` badge.
- **Optional INI Configuration**: `Data\SKSE\Plugins\FSMPDynamicParams.ini` (`[General]` `bAllowVerifiedFallback=true`, `iMinFallbackBones=6`, `iMinFallbackConstraints=2`).
- **Additive C ABI Enum Values**: Appended `FDP_STATE_VERIFYING_FALLBACK = 6` and `FDP_STATE_FALLBACK_FAILED = 7` to `FdpBackendState` (no existing struct sizes or enum values changed; `FDP_API_VERSION_1` remains `0x00010000`).

### Changed
- Bumped plugin metadata (`SKSEPluginInfo`) and runtime banner from `1.0.0` to `1.1.0`.
- Also validates resolved D6Spring2 constraint vftables during snapshot capture and writes when running in fallback mode.

## 1.0.0 — 2026-12-20

First public release on Nexus Mods (packaged as a standalone user FOMOD and a separate developer SDK archive).

### Changed
- Bumped plugin metadata (`SKSEPluginInfo`) and runtime banner from `0.4.0` to `1.0.0`.
- Split the release into two archives:
  - `FSMPDynamicParams-1.0.0-FOMOD.zip` — user installer (single step: choose SE 1.5.97 + AE 1.6.x, AE 1.7.x experimental, or SE 1.5.97 fallback; includes all 4 FSMP 4.1.1 offset profiles, README, and bundled licenses).
  - `FSMPDynamicParams-1.0.0-SDK.zip` — developer SDK (`IFsmpDynamicParams.h`, `SDK-README.md`, `minimal_client.cpp`, reference offset profiles, and license/notice files).
- Licensed the project and SDK as open-source software under the GNU General Public License v3.0 (`GPL-3.0-only`), bundling the verbatim license text in both release archives.
- Added Nexus Mods release documentation (English & Chinese BBCode descriptions, file descriptions, changelog, and permissions checklist).

## 0.4.0 — 2026-12-20

Internal pre-release baseline (no public Nexus release).

### Added
- In-place FSMP runtime parameter backend attaching to `hdt::PreStepEvent` via `SKSE::MessagingInterface` (`"hdtsmp64"`), updating bones and `btGeneric6DofSpring2Constraint` objects without calling `ReloadPhysicsFile`.
- Public C ABI v1.0 (`include/IFsmpDynamicParams.h`), pure POD with explicit `structSize`, exposed via `FDP_GetApiV1` DLL export plus `FDP_MSG_API_V1` broadcast and `FDP_MSG_QUERY_API_V1` query.
- Generic multi-anchor SMP XML interpolator (`src/XmlAnchor.*`) with `<bone-default>` / `<generic-constraint-default>` template support, unordered `(boneA, boneB)` constraint matching, log-lerp for stiffness, linear-lerp for other parameters, and `useLinearReferenceFrameA` mismatch detection (never flipped at runtime).
- Per-actor state & lazy original-value backups keyed by actor `FormID`, with per-actor and global restore plus automatic reset on `kPreLoadGame`.
- FSMP 4.1.1 full 4-variant offset profiles (`noavx`, `avx`, `avx2`, `avx512`) cross-verified against official PDBs.
- Self-contained RFC 6234 SHA-256 (no `bcrypt.dll` dependency).
- Optional 3-page SKSE Menu Framework 3 debug panel (`Probe & Inspector`, `Live Tweaker`, `Anchor Presets`).
- Multi-runtime build pipeline (SE-only, SE+AE1.6 dual, AE1.7 experimental) with equal-length build-path scrubbing.
