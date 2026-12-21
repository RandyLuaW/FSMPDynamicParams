// SPDX-License-Identifier: GPL-3.0-only
#pragma once

/*
 * FSMPDynamicParams - Public C ABI (v1.0; binary-compatible with plugin v1.1.0+)
 *
 * Compatible with C99 and C++11/17/20/23. Safe to call across /MT DLL boundaries:
 * no STL containers, no cross-heap allocations, pure POD structs with explicit structSize.
 *
 * Discovery (choose either):
 *   1. Direct DLL export (recommended, no SKSE messaging load-order issues):
 *        using GetApiFn = const FdpApiV1* (*)(void);
 *        auto mod = GetModuleHandleA("FSMPDynamicParams.dll");
 *        auto fn  = reinterpret_cast<GetApiFn>(GetProcAddress(mod, "FDP_GetApiV1"));
 *        const FdpApiV1* api = fn ? fn() : nullptr;
 *
 *   2. SKSE Messaging:
 *        - Listen on "FSMPDynamicParams" for message type FDP_MSG_API_V1 (broadcast at kPostPostLoad),
 *          where msg->data is `const FdpApiV1*`.
 *        - Or dispatch FDP_MSG_QUERY_API_V1 to "FSMPDynamicParams" with a `const FdpApiV1*` pointer
 *          as data (dataLen = sizeof(const FdpApiV1*)).
 *
 * Threading:
 *   All functions in FdpApiV1 are safe to call from any thread after kPostLoad.
 *   Parameter writes take effect on the next FSMP hdt::PreStepEvent (no XML reload).
 *   Constraint matching uses unordered (boneA, boneB) pairs.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FDP_PLUGIN_NAME      "FSMPDynamicParams"
#define FDP_DLL_NAME         "FSMPDynamicParams.dll"
#define FDP_EXPORT_GET_API   "FDP_GetApiV1"

#define FDP_API_VERSION_1    0x00010000u
#define FDP_MSG_QUERY_API_V1 0x46445000u
#define FDP_MSG_API_V1       0x46445001u

enum FdpResult
{
	FDP_OK                  =  0,
	FDP_ERR_INVALID_ARG     = -1,
	FDP_ERR_NOT_READY       = -2,
	FDP_ERR_NOT_FOUND       = -3,
	FDP_ERR_IO              = -4,
	FDP_ERR_PARSE           = -5,
	FDP_ERR_BAD_STRUCT_SIZE = -6,
	FDP_ERR_INTERNAL        = -7
};

enum FdpBackendState
{
	FDP_STATE_UNINITIALIZED      = 0,
	FDP_STATE_WAITING_FOR_FSMP   = 1,
	FDP_STATE_FSMP_NOT_LOADED    = 2,
	FDP_STATE_UNSUPPORTED_HASH   = 3,
	FDP_STATE_VERSION_MISMATCH   = 4,
	FDP_STATE_READY              = 5,
	FDP_STATE_VERIFYING_FALLBACK = 6,
	FDP_STATE_FALLBACK_FAILED    = 7
};

enum FdpBoneFieldMask
{
	FDP_BONE_GRAVITY  = 1u << 0,
	FDP_BONE_LIN_DAMP = 1u << 1,
	FDP_BONE_ANG_DAMP = 1u << 2,
	FDP_BONE_ALL      = 0x7u
};

enum FdpConstraintFieldMask
{
	FDP_CST_LIN_LOWER = 1u << 0,
	FDP_CST_LIN_UPPER = 1u << 1,
	FDP_CST_LIN_STIFF = 1u << 2,
	FDP_CST_LIN_DAMP  = 1u << 3,
	FDP_CST_LIN_EQ    = 1u << 4,
	FDP_CST_ANG_LOWER = 1u << 5,
	FDP_CST_ANG_UPPER = 1u << 6,
	FDP_CST_ANG_STIFF = 1u << 7,
	FDP_CST_ANG_DAMP  = 1u << 8,
	FDP_CST_ANG_EQ    = 1u << 9,
	FDP_CST_ALL       = 0x3FFu
};

typedef struct FdpStatusV1
{
	uint32_t structSize;
	uint32_t apiVersion;
	uint32_t backendState;
	uint8_t  ready;
	uint8_t  globalEnabled;
	uint8_t  reserved0[2];
	uint64_t fsmpBase;
	int32_t  ifaceVersion[3];
	int32_t  bulletVersion[3];
	uint64_t preStepCount;
	uint32_t activeActors;
	uint32_t activePresets;
	int32_t  appliedBones;
	int32_t  appliedConstraints;
	char     profileLabel[64];
	char     fsmpSha256[65];
	uint8_t  reserved1[7];
} FdpStatusV1;

typedef struct FdpBoneParamsV1
{
	uint32_t structSize;
	uint32_t fieldMask;
	float    gravityFactor;
	float    linearDamping;
	float    angularDamping;
} FdpBoneParamsV1;

typedef struct FdpConstraintParamsV1
{
	uint32_t structSize;
	uint32_t fieldMask;
	float    linLower[3];
	float    linUpper[3];
	float    linStiffness[3];
	float    linDamping[3];
	float    linEquilibrium[3];
	float    angLower[3];
	float    angUpper[3];
	float    angStiffness[3];
	float    angDamping[3];
	float    angEquilibrium[3];
} FdpConstraintParamsV1;

typedef struct FdpPresetInfoV1
{
	uint32_t structSize;
	uint32_t anchorCount;
	uint32_t diffBoneCount;
	uint32_t diffConstraintCount;
	uint32_t refFrameMismatchCount;
	uint32_t reserved;
} FdpPresetInfoV1;

typedef struct FdpApiV1
{
	uint32_t structSize;
	uint32_t apiVersion;

	int32_t (*GetStatus)(FdpStatusV1* outStatus);

	void    (*SetGlobalEnabled)(uint8_t enabled);
	uint8_t (*GetGlobalEnabled)(void);

	int32_t (*SetBoneOverride)(uint32_t actorFormId, const char* boneName, const FdpBoneParamsV1* params);
	int32_t (*ClearBoneOverride)(uint32_t actorFormId, const char* boneName);

	int32_t (*SetConstraintOverride)(uint32_t actorFormId, const char* boneA, const char* boneB, const FdpConstraintParamsV1* params);
	int32_t (*ClearConstraintOverride)(uint32_t actorFormId, const char* boneA, const char* boneB);

	/*
	 * Create an interpolation preset from `count` (>= 2) SMP XML files.
	 * `anchorPositions` may be NULL for uniform spacing in [0, 1].
	 * Only bones/constraints whose values differ across anchors are written at runtime.
	 * `useLinearReferenceFrameA` is never flipped at runtime; mismatches are counted in outInfo.
	 */
	int32_t (*CreatePresetFromXmlFiles)(
		const char* const* xmlPaths,
		uint32_t           count,
		const float*       anchorPositions,
		uint32_t*          outHandle,
		FdpPresetInfoV1*   outInfo);
	int32_t (*DestroyPreset)(uint32_t presetHandle);

	int32_t (*SetActorPresetWeight)(uint32_t actorFormId, uint32_t presetHandle, float t);
	int32_t (*ClearActorPreset)(uint32_t actorFormId, uint32_t presetHandle);

	int32_t (*ClearActorAll)(uint32_t actorFormId, uint8_t restoreOriginals);
	void    (*RestoreAllOriginals)(void);

	void    (*RequestSnapshotCapture)(uint8_t dumpToLog);
	int32_t (*ReadBoneSnapshot)(uint32_t actorFormId, const char* boneName, FdpBoneParamsV1* outParams);
	int32_t (*ReadConstraintSnapshot)(uint32_t actorFormId, const char* boneA, const char* boneB, FdpConstraintParamsV1* outParams);
} FdpApiV1;

typedef const FdpApiV1* (*FdpGetApiV1Fn)(void);

#ifdef __cplusplus
}
#endif
