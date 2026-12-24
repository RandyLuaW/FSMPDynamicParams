// SPDX-License-Identifier: GPL-3.0-only
#include "PCH.h"
#include "Papyrus.h"

#include "IFsmpDynamicParams.h"
#include "ProbeBackend.h"

#include <limits>

namespace FDP::Papyrus
{
	namespace
	{
		constexpr std::string_view kScriptName = "FSMPDynamicParams"sv;

		std::uint32_t ActorToFormId(RE::Actor* a_actor) noexcept
		{
			return a_actor ? a_actor->GetFormID() : 0u;
		}

		bool CopyVec3(const std::vector<float>& a_src, std::array<float, 3>& a_dst) noexcept
		{
			if (a_src.size() != 3) {
				return false;
			}
			for (std::size_t i = 0; i < 3; ++i) {
				if (!std::isfinite(a_src[i])) {
					return false;
				}
				a_dst[i] = a_src[i];
			}
			return true;
		}

		std::int32_t GetApiVersion(RE::StaticFunctionTag*)
		{
			return static_cast<std::int32_t>(FDP_API_VERSION_1);
		}

		std::string GetPluginVersion(RE::StaticFunctionTag*)
		{
			return kVersionStr;
		}

		std::string GetRuntimeFlavour(RE::StaticFunctionTag*)
		{
			switch (REL::Module::GetRuntime()) {
			case REL::Module::Runtime::SE:
				return "SE";
			case REL::Module::Runtime::AE:
				return "AE";
			case REL::Module::Runtime::VR:
				return "VR";
			default:
				return "Unknown";
			}
		}

		bool IsReady(RE::StaticFunctionTag*)
		{
			return ProbeBackend::GetSingleton().GetStatus().state == BackendState::kReady;
		}

		std::int32_t GetBackendState(RE::StaticFunctionTag*)
		{
			return static_cast<std::int32_t>(ProbeBackend::GetSingleton().GetStatus().state);
		}

		std::string GetProfileLabel(RE::StaticFunctionTag*)
		{
			return ProbeBackend::GetSingleton().GetStatus().offsetLabel;
		}

		void SetGlobalEnabled(RE::StaticFunctionTag*, bool a_enabled)
		{
			ProbeBackend::GetSingleton().SetGlobalEnabled(a_enabled);
		}

		bool GetGlobalEnabled(RE::StaticFunctionTag*)
		{
			return ProbeBackend::GetSingleton().GetGlobalEnabled();
		}

		std::int32_t SetBoneGravity(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneName, float a_gravity)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneName.empty() || !std::isfinite(a_gravity)) {
				return FDP_ERR_INVALID_ARG;
			}
			BoneParamValues v{};
			v.fieldMask = kBoneMaskGravity;
			v.gravityFactor = a_gravity;
			return ProbeBackend::GetSingleton().SetBoneOverride(fid, a_boneName, v);
		}

		std::int32_t SetBoneDamping(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneName, float a_linDamp, float a_angDamp)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneName.empty() || !std::isfinite(a_linDamp) || !std::isfinite(a_angDamp)) {
				return FDP_ERR_INVALID_ARG;
			}
			BoneParamValues v{};
			v.fieldMask = kBoneMaskLinDamp | kBoneMaskAngDamp;
			v.linDamping = a_linDamp;
			v.angDamping = a_angDamp;
			return ProbeBackend::GetSingleton().SetBoneOverride(fid, a_boneName, v);
		}

		std::int32_t SetBoneOverride(
			RE::StaticFunctionTag*,
			RE::Actor*   a_actor,
			std::string  a_boneName,
			std::int32_t a_fieldMask,
			float        a_gravity,
			float        a_linDamp,
			float        a_angDamp)
		{
			const auto fid = ActorToFormId(a_actor);
			const auto mask = static_cast<std::uint32_t>(a_fieldMask) & FDP_BONE_ALL;
			if (fid == 0 || a_boneName.empty() || mask == 0) {
				return FDP_ERR_INVALID_ARG;
			}
			BoneParamValues v{};
			v.fieldMask = mask;
			v.gravityFactor = a_gravity;
			v.linDamping = a_linDamp;
			v.angDamping = a_angDamp;
			return ProbeBackend::GetSingleton().SetBoneOverride(fid, a_boneName, v);
		}

		std::int32_t ClearBoneOverride(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneName)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneName.empty()) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().ClearBoneOverride(fid, a_boneName);
		}

		std::int32_t SetConstraintVec3(
			RE::Actor*         a_actor,
			const std::string& a_boneA,
			const std::string& a_boneB,
			std::uint32_t      a_mask,
			float              a_x,
			float              a_y,
			float              a_z)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneA.empty() || a_boneB.empty() ||
				!std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
				return FDP_ERR_INVALID_ARG;
			}
			ConstraintParamValues v{};
			v.fieldMask = a_mask;
			const std::array<float, 3> vec{ a_x, a_y, a_z };
			switch (a_mask) {
			case kCstMaskLinStiff: v.linStiff = vec; break;
			case kCstMaskLinDamp:  v.linDamp = vec; break;
			case kCstMaskLinEq:    v.linEq = vec; break;
			case kCstMaskAngStiff: v.angStiff = vec; break;
			case kCstMaskAngDamp:  v.angDamp = vec; break;
			case kCstMaskAngEq:    v.angEq = vec; break;
			default: return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().SetConstraintOverride(fid, a_boneA, a_boneB, v);
		}

		std::int32_t SetConstraintLinearStiffness(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskLinStiff, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintLinearDamping(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskLinDamp, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintLinearEquilibrium(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskLinEq, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintLinearLimits(
			RE::StaticFunctionTag*,
			RE::Actor*         a_actor,
			std::string        a_boneA,
			std::string        a_boneB,
			std::vector<float> a_lower,
			std::vector<float> a_upper)
		{
			const auto fid = ActorToFormId(a_actor);
			ConstraintParamValues v{};
			if (fid == 0 || a_boneA.empty() || a_boneB.empty() ||
				!CopyVec3(a_lower, v.linLo) || !CopyVec3(a_upper, v.linHi)) {
				return FDP_ERR_INVALID_ARG;
			}
			v.fieldMask = kCstMaskLinLo | kCstMaskLinHi;
			return ProbeBackend::GetSingleton().SetConstraintOverride(fid, a_boneA, a_boneB, v);
		}

		std::int32_t SetConstraintAngularStiffness(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskAngStiff, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintAngularDamping(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskAngDamp, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintAngularEquilibrium(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB, float a_x, float a_y, float a_z)
		{
			return SetConstraintVec3(a_actor, a_boneA, a_boneB, kCstMaskAngEq, a_x, a_y, a_z);
		}

		std::int32_t SetConstraintAngularLimits(
			RE::StaticFunctionTag*,
			RE::Actor*         a_actor,
			std::string        a_boneA,
			std::string        a_boneB,
			std::vector<float> a_lower,
			std::vector<float> a_upper)
		{
			const auto fid = ActorToFormId(a_actor);
			ConstraintParamValues v{};
			if (fid == 0 || a_boneA.empty() || a_boneB.empty() ||
				!CopyVec3(a_lower, v.angLo) || !CopyVec3(a_upper, v.angHi)) {
				return FDP_ERR_INVALID_ARG;
			}
			v.fieldMask = kCstMaskAngLo | kCstMaskAngHi;
			return ProbeBackend::GetSingleton().SetConstraintOverride(fid, a_boneA, a_boneB, v);
		}

		std::int32_t ClearConstraintOverride(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneA, std::string a_boneB)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneA.empty() || a_boneB.empty()) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().ClearConstraintOverride(fid, a_boneA, a_boneB);
		}

		constexpr std::size_t kMaxPresetAnchors = 64;  // Guard against OpenPapyrus 65,536-element dynamic arrays.

		// Returns preset handle (> 0) on success, or negative FdpResult code on failure.
		std::int32_t CreatePresetFromXmlFiles(
			RE::StaticFunctionTag*,
			std::vector<std::string> a_xmlPaths,
			std::vector<float>       a_anchorPositions)
		{
			if (a_xmlPaths.size() < 2 || a_xmlPaths.size() > kMaxPresetAnchors) {
				return FDP_ERR_INVALID_ARG;
			}
			if (!a_anchorPositions.empty() && a_anchorPositions.size() != a_xmlPaths.size()) {
				return FDP_ERR_INVALID_ARG;
			}
			std::uint32_t handle = 0;
			const auto    rc = ProbeBackend::GetSingleton().CreatePresetFromXmlFiles(
                a_xmlPaths, a_anchorPositions, handle, nullptr, nullptr);
			if (rc != FDP_OK) {
				return rc;
			}
			if (handle == 0 || handle > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
				return FDP_ERR_INTERNAL;
			}
			return static_cast<std::int32_t>(handle);
		}

		std::int32_t CreatePresetUniform(RE::StaticFunctionTag*, std::vector<std::string> a_xmlPaths)
		{
			return CreatePresetFromXmlFiles(nullptr, std::move(a_xmlPaths), {});
		}

		std::int32_t DestroyPreset(RE::StaticFunctionTag*, std::int32_t a_presetHandle)
		{
			if (a_presetHandle <= 0) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().DestroyPreset(static_cast<std::uint32_t>(a_presetHandle));
		}

		std::int32_t SetActorPresetWeight(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_presetHandle, float a_weight)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_presetHandle <= 0 || !std::isfinite(a_weight)) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().SetActorPresetWeight(
				fid, static_cast<std::uint32_t>(a_presetHandle), a_weight);
		}

		std::int32_t ClearActorPreset(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_presetHandle)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_presetHandle <= 0) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().ClearActorPreset(
				fid, static_cast<std::uint32_t>(a_presetHandle));
		}

		std::int32_t ClearActorAll(RE::StaticFunctionTag*, RE::Actor* a_actor, bool a_restoreOriginals)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0) {
				return FDP_ERR_INVALID_ARG;
			}
			return ProbeBackend::GetSingleton().ClearActorAll(fid, a_restoreOriginals);
		}

		void RestoreAllOriginals(RE::StaticFunctionTag*)
		{
			ProbeBackend::GetSingleton().RestoreAllOriginals();
		}

		void RequestSnapshotCapture(RE::StaticFunctionTag*, bool a_dumpToLog)
		{
			ProbeBackend::GetSingleton().RequestCapture(a_dumpToLog);
		}

		std::int32_t GetLastSnapshotSeq(RE::StaticFunctionTag*)
		{
			return static_cast<std::int32_t>(ProbeBackend::GetSingleton().GetLastCaptureSeq() & 0x7FFFFFFFu);
		}

		std::vector<float> ReadBoneSnapshot(RE::StaticFunctionTag*, RE::Actor* a_actor, std::string a_boneName)
		{
			const auto fid = ActorToFormId(a_actor);
			if (fid == 0 || a_boneName.empty()) {
				return {};
			}
			BoneParamValues v{};
			if (!ProbeBackend::GetSingleton().ReadBoneFromSnapshot(fid, a_boneName, v)) {
				return {};
			}
			return { v.gravityFactor, v.linDamping, v.angDamping };
		}
	}

	bool RegisterFunctions(RE::BSScript::IVirtualMachine* a_vm)
	{
		if (!a_vm) {
			return false;
		}

		a_vm->RegisterFunction("GetApiVersion"sv, kScriptName, GetApiVersion, true);
		a_vm->RegisterFunction("GetPluginVersion"sv, kScriptName, GetPluginVersion, true);
		a_vm->RegisterFunction("GetRuntimeFlavour"sv, kScriptName, GetRuntimeFlavour, true);
		a_vm->RegisterFunction("IsReady"sv, kScriptName, IsReady, true);
		a_vm->RegisterFunction("GetBackendState"sv, kScriptName, GetBackendState, true);
		a_vm->RegisterFunction("GetProfileLabel"sv, kScriptName, GetProfileLabel, true);
		a_vm->RegisterFunction("SetGlobalEnabled"sv, kScriptName, SetGlobalEnabled, true);
		a_vm->RegisterFunction("GetGlobalEnabled"sv, kScriptName, GetGlobalEnabled, true);

		a_vm->RegisterFunction("SetBoneGravity"sv, kScriptName, SetBoneGravity, true);
		a_vm->RegisterFunction("SetBoneDamping"sv, kScriptName, SetBoneDamping, true);
		a_vm->RegisterFunction("SetBoneOverride"sv, kScriptName, SetBoneOverride, true);
		a_vm->RegisterFunction("ClearBoneOverride"sv, kScriptName, ClearBoneOverride, true);

		a_vm->RegisterFunction("SetConstraintLinearStiffness"sv, kScriptName, SetConstraintLinearStiffness, true);
		a_vm->RegisterFunction("SetConstraintLinearDamping"sv, kScriptName, SetConstraintLinearDamping, true);
		a_vm->RegisterFunction("SetConstraintLinearLimits"sv, kScriptName, SetConstraintLinearLimits, true);
		a_vm->RegisterFunction("SetConstraintLinearEquilibrium"sv, kScriptName, SetConstraintLinearEquilibrium, true);
		a_vm->RegisterFunction("SetConstraintAngularStiffness"sv, kScriptName, SetConstraintAngularStiffness, true);
		a_vm->RegisterFunction("SetConstraintAngularDamping"sv, kScriptName, SetConstraintAngularDamping, true);
		a_vm->RegisterFunction("SetConstraintAngularLimits"sv, kScriptName, SetConstraintAngularLimits, true);
		a_vm->RegisterFunction("SetConstraintAngularEquilibrium"sv, kScriptName, SetConstraintAngularEquilibrium, true);
		a_vm->RegisterFunction("ClearConstraintOverride"sv, kScriptName, ClearConstraintOverride, true);

		a_vm->RegisterFunction("CreatePresetFromXmlFiles"sv, kScriptName, CreatePresetFromXmlFiles, true);
		a_vm->RegisterFunction("CreatePresetUniform"sv, kScriptName, CreatePresetUniform, true);
		a_vm->RegisterFunction("DestroyPreset"sv, kScriptName, DestroyPreset, true);
		a_vm->RegisterFunction("SetActorPresetWeight"sv, kScriptName, SetActorPresetWeight, true);
		a_vm->RegisterFunction("ClearActorPreset"sv, kScriptName, ClearActorPreset, true);

		a_vm->RegisterFunction("ClearActorAll"sv, kScriptName, ClearActorAll, true);
		a_vm->RegisterFunction("RestoreAllOriginals"sv, kScriptName, RestoreAllOriginals, true);

		a_vm->RegisterFunction("RequestSnapshotCapture"sv, kScriptName, RequestSnapshotCapture, true);
		a_vm->RegisterFunction("GetLastSnapshotSeq"sv, kScriptName, GetLastSnapshotSeq, true);
		a_vm->RegisterFunction("ReadBoneSnapshot"sv, kScriptName, ReadBoneSnapshot, true);

		return true;
	}
}
