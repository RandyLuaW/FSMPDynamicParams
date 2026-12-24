; SPDX-License-Identifier: GPL-3.0-only
; FSMPDynamicParams v1.2.0 - Native Papyrus API (SE / AE / VR)
;
; Result codes (matching IFsmpDynamicParams.h FdpResult):
;    0 = FDP_OK
;   -1 = FDP_ERR_INVALID_ARG
;   -2 = FDP_ERR_NOT_READY
;   -3 = FDP_ERR_NOT_FOUND
;   -4 = FDP_ERR_IO
;   -5 = FDP_ERR_PARSE
;   -6 = FDP_ERR_BAD_STRUCT_SIZE
;   -7 = FDP_ERR_INTERNAL
;
; Backend states (matching FdpBackendState):
;   0 = Uninitialized, 1 = WaitingForFsmp, 2 = FsmpNotLoaded,
;   3 = UnsupportedHash, 4 = VersionMismatch, 5 = Ready,
;   6 = VerifyingFallback, 7 = FallbackFailed
;
; Bone field mask bits (for SetBoneOverride):
;   1 = GravityFactor, 2 = LinearDamping, 4 = AngularDamping, 7 = All

Scriptname FSMPDynamicParams Hidden

; --- Version & Status ---
Int Function GetApiVersion() Global Native
String Function GetPluginVersion() Global Native
String Function GetRuntimeFlavour() Global Native
Bool Function IsReady() Global Native
Int Function GetBackendState() Global Native
String Function GetProfileLabel() Global Native
Function SetGlobalEnabled(Bool abEnabled) Global Native
Bool Function GetGlobalEnabled() Global Native

; --- Single-Bone Overrides ---
Int Function SetBoneGravity(Actor akActor, String asBoneName, Float afGravity) Global Native
Int Function SetBoneDamping(Actor akActor, String asBoneName, Float afLinDamp, Float afAngDamp) Global Native
Int Function SetBoneOverride(Actor akActor, String asBoneName, Int aiFieldMask, Float afGravity, Float afLinDamp, Float afAngDamp) Global Native
Int Function ClearBoneOverride(Actor akActor, String asBoneName) Global Native

; --- Single-Constraint Overrides (unordered boneA / boneB pair) ---
Int Function SetConstraintLinearStiffness(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function SetConstraintLinearDamping(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function SetConstraintLinearLimits(Actor akActor, String asBoneA, String asBoneB, Float[] afLower, Float[] afUpper) Global Native
Int Function SetConstraintLinearEquilibrium(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function SetConstraintAngularStiffness(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function SetConstraintAngularDamping(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function SetConstraintAngularLimits(Actor akActor, String asBoneA, String asBoneB, Float[] afLower, Float[] afUpper) Global Native
Int Function SetConstraintAngularEquilibrium(Actor akActor, String asBoneA, String asBoneB, Float afX, Float afY, Float afZ) Global Native
Int Function ClearConstraintOverride(Actor akActor, String asBoneA, String asBoneB) Global Native

; --- Multi-Anchor XML Presets ---
; Returns preset handle (> 0) on success, or negative FdpResult code on failure.
; Supports 2 to 64 anchor XML files (capped for safety under OpenPapyrus's 65,536 array limit).
; Pass an empty afAnchorPositions array (or use CreatePresetUniform) for uniform [0, 1] spacing.
Int Function CreatePresetFromXmlFiles(String[] asXmlPaths, Float[] afAnchorPositions) Global Native
Int Function CreatePresetUniform(String[] asXmlPaths) Global Native
Int Function DestroyPreset(Int aiPresetHandle) Global Native
Int Function SetActorPresetWeight(Actor akActor, Int aiPresetHandle, Float afWeight) Global Native
Int Function ClearActorPreset(Actor akActor, Int aiPresetHandle) Global Native

; --- Cleanup & Restore ---
Int Function ClearActorAll(Actor akActor, Bool abRestoreOriginals) Global Native
Function RestoreAllOriginals() Global Native

; --- Snapshots ---
Function RequestSnapshotCapture(Bool abDumpToLog) Global Native
; Monotonic sequence number (0..2147483647, wraps) updated after a capture is published.
; Under OpenPapyrus, back-to-back native calls can execute in the same Update window;
; poll until GetLastSnapshotSeq() != prevSeq before calling ReadBoneSnapshot().
Int Function GetLastSnapshotSeq() Global Native
; Returns [gravityFactor, linearDamping, angularDamping], or empty array if unavailable.
Float[] Function ReadBoneSnapshot(Actor akActor, String asBoneName) Global Native
