#include "PCH.h"
#include "ProbeBackend.h"

#include <excpt.h>

namespace FDP
{
	namespace
	{
		constexpr std::size_t      kMaxCapturedStaticBones = 2048;
		constexpr std::size_t      kMaxCapturedDynamicBones = 4096;
		constexpr std::size_t      kMaxCapturedConstraints = 2048;
		constexpr std::uint64_t    kAutoCaptureDelaySteps = 90;
		constexpr std::string_view kAutoRenamePrefix = "hdtSSEPhysics_AutoRename_";

		template <class T>
		inline T ReadAt(std::uintptr_t a_base, std::uint32_t a_off) noexcept
		{
			T val{};
			std::memcpy(&val, reinterpret_cast<const void*>(a_base + a_off), sizeof(T));
			return val;
		}

		template <class T>
		inline void WriteAt(std::uintptr_t a_base, std::uint32_t a_off, const T& a_val) noexcept
		{
			std::memcpy(reinterpret_cast<void*>(a_base + a_off), &a_val, sizeof(T));
		}

		inline float ClampFinite(float a_v, float a_lo, float a_hi, float a_fallback = 0.0f) noexcept
		{
			if (!std::isfinite(a_v)) return a_fallback;
			return std::clamp(a_v, a_lo, a_hi);
		}

		inline bool IsPlausibleUserPtr(std::uintptr_t a_ptr) noexcept
		{
			return a_ptr >= 0x10000ULL && (a_ptr & 0x7ULL) == 0ULL && a_ptr < 0x0000800000000000ULL;
		}

		inline std::string ReadFixedStringSafe(std::uintptr_t a_base, std::uint32_t a_off)
		{
			const auto raw = ReadAt<const char*>(a_base, a_off);
			if (!raw) return {};
			return std::string(raw, ::strnlen(raw, 256));
		}

		inline bool IsAutoRenameName(std::string_view a_name) noexcept
		{
			return a_name.size() >= kAutoRenamePrefix.size() &&
			       a_name.substr(0, kAutoRenamePrefix.size()) == kAutoRenamePrefix;
		}

		inline std::string SafeCStr(const char* a_raw, std::size_t a_maxLen = 256)
		{
			if (!a_raw || !IsPlausibleUserPtr(reinterpret_cast<std::uintptr_t>(a_raw))) return {};
			return std::string(a_raw, ::strnlen(a_raw, a_maxLen));
		}

		template <class T>
		inline bool SafeReadT(std::uintptr_t a_base, std::uint32_t a_off, T& a_out) noexcept
		{
			return SafeReadMemory(a_base + a_off, &a_out, sizeof(T));
		}

		struct ProbeSkelPod
		{
			std::uintptr_t namePtr;
			std::uint32_t  actorFormId;
			bool           nodeMatch;
		};

		bool TryInspectNiNodePod(
			std::uintptr_t       a_skelPtr,
			const std::uint64_t* a_playerNodes,
			std::size_t          a_nodeCount,
			ProbeSkelPod*        a_out) noexcept
		{
			a_out->namePtr = 0;
			a_out->actorFormId = 0;
			a_out->nodeMatch = false;
			if (!IsPlausibleUserPtr(a_skelPtr)) return false;
			__try {
				const auto* node = reinterpret_cast<const RE::NiAVObject*>(a_skelPtr);
				a_out->namePtr = reinterpret_cast<std::uintptr_t>(node->name.c_str());
				const auto* cur = node;
				for (int depth = 0; depth < 8 && cur && IsPlausibleUserPtr(reinterpret_cast<std::uintptr_t>(cur)); ++depth) {
					const auto curAddr = reinterpret_cast<std::uintptr_t>(cur);
					if (!a_out->nodeMatch) {
						for (std::size_t k = 0; k < a_nodeCount; ++k) {
							if (a_playerNodes[k] && a_playerNodes[k] == curAddr) {
								a_out->nodeMatch = true;
								break;
							}
						}
					}
					if (a_out->actorFormId == 0) {
						if (auto* ref = cur->GetUserData(); ref && IsPlausibleUserPtr(reinterpret_cast<std::uintptr_t>(ref))) {
							a_out->actorFormId = ref->GetFormID();
						}
					}
					if (a_out->nodeMatch && a_out->actorFormId != 0) break;
					cur = cur->parent;
				}
				return true;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				a_out->namePtr = 0;
				a_out->actorFormId = 0;
				a_out->nodeMatch = false;
				return false;
			}
		}

		void OnFsmpMsgCallback(SKSE::MessagingInterface::Message* a_msg)
		{
			if (!a_msg) return;
			if (a_msg->type == 0) {
				ProbeBackend::GetSingleton().OnFsmpInterfaceMessage(a_msg->data);
			}
		}

		struct SkelCheckResult
		{
			std::string   nodeName;
			std::uint32_t actorFormId{ 0 };
			bool          isPlayerMatched{ false };
			std::string   matchSource{ "none" };
		};

		SkelCheckResult CheckSkeletonOwner(
			std::uintptr_t                      a_skelPtr,
			std::uint32_t                       a_playerFormId,
			const std::array<std::uint64_t, 6>& a_playerNodes)
		{
			SkelCheckResult res{};
			if (!IsPlausibleUserPtr(a_skelPtr)) return res;
			auto* node = reinterpret_cast<const RE::NiAVObject*>(a_skelPtr);
			res.nodeName = SafeCStr(node->name.c_str());

			bool  nodeMatch = false;
			auto* cur = node;
			for (int depth = 0; depth < 8 && cur && IsPlausibleUserPtr(reinterpret_cast<std::uintptr_t>(cur)); ++depth) {
				const auto curAddr = reinterpret_cast<std::uintptr_t>(cur);
				if (!nodeMatch) {
					for (auto cand : a_playerNodes) {
						if (cand && cand == curAddr) { nodeMatch = true; break; }
					}
				}
				if (res.actorFormId == 0) {
					if (auto* ref = cur->GetUserData(); ref && IsPlausibleUserPtr(reinterpret_cast<std::uintptr_t>(ref))) {
						res.actorFormId = ref->GetFormID();
					}
				}
				if (nodeMatch && res.actorFormId != 0) break;
				cur = cur->parent;
			}

			if (res.actorFormId != 0 && a_playerFormId != 0 && res.actorFormId != a_playerFormId) {
				res.isPlayerMatched = false;
				res.matchSource = "npc";
				return res;
			}

			const bool formMatch = (a_playerFormId != 0 && res.actorFormId == a_playerFormId);
			if (formMatch && nodeMatch) {
				res.isPlayerMatched = true;
				res.matchSource = "form+node";
			} else if (formMatch) {
				res.isPlayerMatched = true;
				res.matchSource = "formId";
			} else if (nodeMatch && res.actorFormId == 0) {
				res.actorFormId = a_playerFormId;
				res.isPlayerMatched = true;
				res.matchSource = "node";
			}
			return res;
		}

		void MergeBoneParams(BoneParamValues& a_dst, const BoneParamValues& a_src) noexcept
		{
			if (a_src.fieldMask & kBoneMaskGravity) a_dst.gravityFactor = a_src.gravityFactor;
			if (a_src.fieldMask & kBoneMaskLinDamp) a_dst.linDamping = a_src.linDamping;
			if (a_src.fieldMask & kBoneMaskAngDamp) a_dst.angDamping = a_src.angDamping;
			a_dst.fieldMask |= a_src.fieldMask;
		}

		void MergeConstraintParams(ConstraintParamValues& a_dst, const ConstraintParamValues& a_src) noexcept
		{
			if (a_src.fieldMask & kCstMaskLinLo) a_dst.linLo = a_src.linLo;
			if (a_src.fieldMask & kCstMaskLinHi) a_dst.linHi = a_src.linHi;
			if (a_src.fieldMask & kCstMaskLinStiff) a_dst.linStiff = a_src.linStiff;
			if (a_src.fieldMask & kCstMaskLinDamp) a_dst.linDamp = a_src.linDamp;
			if (a_src.fieldMask & kCstMaskLinEq) a_dst.linEq = a_src.linEq;
			if (a_src.fieldMask & kCstMaskAngLo) a_dst.angLo = a_src.angLo;
			if (a_src.fieldMask & kCstMaskAngHi) a_dst.angHi = a_src.angHi;
			if (a_src.fieldMask & kCstMaskAngStiff) a_dst.angStiff = a_src.angStiff;
			if (a_src.fieldMask & kCstMaskAngDamp) a_dst.angDamp = a_src.angDamp;
			if (a_src.fieldMask & kCstMaskAngEq) a_dst.angEq = a_src.angEq;
			a_dst.fieldMask |= a_src.fieldMask;
		}

		PresetSummary MakeSummary(std::uint32_t a_handle, const AnchorPreset& a_p)
		{
			PresetSummary s{};
			s.handle = a_handle;
			s.anchorCount = static_cast<std::uint32_t>(a_p.positions.size());
			s.diffBoneCount = static_cast<std::uint32_t>(a_p.boneTracks.size());
			s.diffConstraintCount = static_cast<std::uint32_t>(a_p.constraintTracks.size());
			s.refFrameMismatchCount = a_p.refFrameMismatchCount;
			s.sourcePaths = a_p.sourcePaths;
			s.warnings = a_p.warnings;
			return s;
		}

		template <class V>
		std::uint32_t CountNestedBones(
			const std::unordered_map<std::uint32_t, std::unordered_map<std::string, V>>& a_map)
		{
			std::uint32_t total = 0;
			for (const auto& [_, inner] : a_map) {
				total += static_cast<std::uint32_t>(inner.size());
			}
			return total;
		}
	}

	const char* BackendStateToString(BackendState a_state)
	{
		switch (a_state) {
		case BackendState::kUninitialized:   return "Uninitialized";
		case BackendState::kWaitingForFsmp:  return "WaitingForFSMP";
		case BackendState::kFsmpNotLoaded:   return "FsmpNotLoaded";
		case BackendState::kUnsupportedHash: return "UnsupportedHash";
		case BackendState::kVersionMismatch: return "VersionMismatch";
		case BackendState::kReady:             return "Ready";
		case BackendState::kVerifyingFallback: return "VerifyingFallback";
		case BackendState::kFallbackFailed:    return "FallbackFailed";
		default:                               return "Unknown";
		}
	}

	ProbeBackend& ProbeBackend::GetSingleton()
	{
		static ProbeBackend inst;
		return inst;
	}

	void ProbeBackend::OnPluginLoad()
	{
		std::scoped_lock lk(_mutex);
		_state = BackendState::kWaitingForFsmp;
		_reason = "Waiting for kPostLoad to inspect hdtsmp64.dll";
	}

	void ProbeBackend::LogModuleIdentityLocked(const char* a_prefix) const
	{
		const char* modName = _module.moduleNameUtf8.empty() ? "hdtsmp64.dll" : _module.moduleNameUtf8.c_str();
		logger::info("{} module='{}' base=0x{:X} imageSize=0x{:X} fileSize={} sha256={} (fromIface={})",
			a_prefix, modName, _module.baseAddress, _module.sizeOfImage, _module.fileSize,
			_module.sha256Lower, _module.resolvedFromInterface);
		logger::info("{} diag fileVer='{}' skseName='{}' skseVer='{}' pdb='{}' guidAge='{}'",
			a_prefix,
			_module.fileVersion.empty() ? "-" : _module.fileVersion,
			_module.sksePluginName.empty() ? "-" : _module.sksePluginName,
			_module.sksePluginVersion.empty() ? "-" : _module.sksePluginVersion,
			_module.pdbName.empty() ? "-" : _module.pdbName,
			_module.pdbGuidAge.empty() ? "-" : _module.pdbGuidAge);
	}

	void ProbeBackend::ResolveSha256ProfileLocked()
	{
		if (!_module.loaded || _hasOffsets) return;
		auto resolved = ResolveOffsetsForSha256(_module.sha256Lower, kOffsetsDir);
		if (!resolved) {
			return;
		}
		_offsets = std::move(*resolved);
		_hasOffsets = true;
		_isFallbackMode = false;
		_expectedRbVft = _offsets.rvaRigidBodyVftable ? (_module.baseAddress + _offsets.rvaRigidBodyVftable) : 0;
		_expectedBoneVft = _offsets.rvaSkyrimBoneVftable ? (_module.baseAddress + _offsets.rvaSkyrimBoneVftable) : 0;
		_expectedD6s2Vfts.clear();
		logger::info("[Backend] Matched exact SHA-256 offset profile '{}' (source={})", _offsets.label, _offsets.source);
	}

	void ProbeBackend::OnPostLoad()
	{
		std::scoped_lock lk(_mutex);
		_config = LoadRuntimeConfig(kConfigIniPath);
		logger::info("[Backend] Config ({}): allowVerifiedFallback={}, minBones={}, minConstraints={}",
			_config.loadedFromFile ? kConfigIniPath : "defaults",
			_config.allowVerifiedFallback, _config.minFallbackBones, _config.minFallbackConstraints);

		// Always register listener first so renamed FSMP DLLs can still be discovered via PluginInterface*.
		if (!_msgListenerOk) {
			if (auto* msg = SKSE::GetMessagingInterface()) {
				_msgListenerOk = msg->RegisterListener(kFsmpPluginName, OnFsmpMsgCallback);
				logger::info("[Backend] RegisterListener('{}') at kPostLoad = {}", kFsmpPluginName, _msgListenerOk);
			}
		}

		_module = InspectFsmpModule(0);
		if (!_module.loaded) {
			_state = BackendState::kWaitingForFsmp;
			_reason = "hdtsmp64.dll not found by name yet; waiting for PluginInterface";
			logger::info("[Backend] hdtsmp64.dll not found by name at kPostLoad; will resolve from PluginInterface* if renamed");
			return;
		}

		LogModuleIdentityLocked("[Backend]");
		ResolveSha256ProfileLocked();
		if (!_hasOffsets) {
			_state = BackendState::kWaitingForFsmp;
			_reason = "No exact SHA-256 profile; waiting for PluginInterface handshake";
			logger::info("[Backend] No exact SHA-256 profile for {}; waiting for PluginInterface handshake", _module.sha256Lower);
		}
		TryAttachLocked();
	}

	void ProbeBackend::OnFsmpInterfaceMessage(void* a_data)
	{
		std::scoped_lock lk(_mutex);
		if (!a_data) {
			logger::warn("[Backend] Received null PluginInterface pointer from '{}'", kFsmpPluginName);
			return;
		}
		_iface = static_cast<hdt::PluginInterface*>(a_data);
		_verInfo = _iface->getVersionInfo();
		logger::info("[Backend] Received PluginInterface* = 0x{:X}, interface={}.{}.{}, bullet={}.{}.{}",
			reinterpret_cast<std::uintptr_t>(_iface),
			_verInfo.interfaceVersion.major, _verInfo.interfaceVersion.minor, _verInfo.interfaceVersion.patch,
			_verInfo.bulletVersion.major, _verInfo.bulletVersion.minor, _verInfo.bulletVersion.patch);

		// Resolve/verify owning DLL from PluginInterface vtable (handles renamed or multiple FSMP DLLs).
		std::uintptr_t ifaceVft = 0;
		const auto     hintAddr = SafeReadT<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(a_data), 0, ifaceVft) && ifaceVft
		                              ? ifaceVft
		                              : reinterpret_cast<std::uintptr_t>(a_data);
		const bool outsideCurrent = _module.loaded && _module.sizeOfImage > 0 &&
		                            (hintAddr < _module.baseAddress || hintAddr >= _module.baseAddress + _module.sizeOfImage);
		if (!_module.loaded || outsideCurrent) {
			if (outsideCurrent) {
				logger::warn("[Backend] PluginInterface vftable 0x{:X} is outside '{}'; re-inspecting owning module",
					hintAddr, _module.moduleNameUtf8);
				_hasOffsets = false;
				_isFallbackMode = false;
				_rtti = {};
			}
			_module = InspectFsmpModule(hintAddr);
			if (_module.loaded) {
				LogModuleIdentityLocked("[Backend] [FromIface]");
				ResolveSha256ProfileLocked();
			} else {
				logger::warn("[Backend] Could not resolve owning module for PluginInterface*");
			}
		}

		TryAttachLocked();
	}

	void ProbeBackend::TryAttachLocked()
	{
		if (_listenerAttached || !_iface || !_module.loaded) return;

		if (_hasOffsets && !_isFallbackMode) {
			if (_verInfo.interfaceVersion.major != _offsets.expectedIfaceMajor ||
				_verInfo.bulletVersion.major != _offsets.expectedBulletMajor ||
				_verInfo.bulletVersion.minor != _offsets.expectedBulletMinor) {
				_state = BackendState::kVersionMismatch;
				_reason = "FSMP PluginInterface/Bullet version mismatch with offset profile";
				logger::error("[Backend] {} (got iface={} bullet={}.{}, expected iface={} bullet={}.{})",
					_reason,
					_verInfo.interfaceVersion.major, _verInfo.bulletVersion.major, _verInfo.bulletVersion.minor,
					_offsets.expectedIfaceMajor, _offsets.expectedBulletMajor, _offsets.expectedBulletMinor);
				return;
			}

			_fallbackPhase.store(0, std::memory_order_release);
			_iface->addListener(static_cast<RE::BSTEventSink<hdt::PreStepEvent>*>(this));
			_listenerAttached = true;
			_state = BackendState::kReady;
			_reason = "Attached via exact SHA-256 profile (" + _offsets.source + ")";
			_ready.store(true, std::memory_order_release);
			logger::info("[Backend] Attached to hdt::PreStepEvent (ready, verified-sha256)");
			return;
		}

		// Unknown SHA-256: scan RTTI once for diagnostics and optional read-only closed-loop fallback.
		if (!_rtti.scanned) {
			_rtti = ScanFsmpRttiVftables(_module.baseAddress, _module.sizeOfImage);
		}
		if (!_diagLogged) {
			_diagLogged = true;
			logger::warn("[Backend] [Diag] Unknown FSMP build: rtti=[{}]", FormatRttiSummary(_rtti));
		}

		if (!_config.allowVerifiedFallback) {
			_state = BackendState::kUnsupportedHash;
			_reason = "No exact SHA-256 profile and verified fallback is disabled in INI";
			logger::warn("[Backend] {} (sha256={})", _reason, _module.sha256Lower);
			return;
		}

		if (_verInfo.interfaceVersion.major != 2 ||
			_verInfo.bulletVersion.major != 3 ||
			_verInfo.bulletVersion.minor != 24) {
			_state = BackendState::kVersionMismatch;
			_reason = "Fallback only supports FSMP interface 2.x / Bullet 3.24.x (staying inactive)";
			logger::warn("[Backend] {} (got iface={}.{}.{} bullet={}.{}.{})",
				_reason,
				_verInfo.interfaceVersion.major, _verInfo.interfaceVersion.minor, _verInfo.interfaceVersion.patch,
				_verInfo.bulletVersion.major, _verInfo.bulletVersion.minor, _verInfo.bulletVersion.patch);
			return;
		}

		if (_rtti.skyrimBoneMatchCount != 1 || _rtti.rvaSkyrimBoneVftable == 0 ||
			_rtti.rigidBodyMatchCount != 1 || _rtti.rvaRigidBodyVftable == 0 ||
			_rtti.rvaD6Spring2Vftables.empty()) {
			_state = BackendState::kUnsupportedHash;
			_reason = "RTTI vftable resolution incomplete (" + FormatRttiSummary(_rtti) + "); refusing unverified fallback";
			logger::warn("[Backend] {}", _reason);
			return;
		}

		_offsets = MakeFsmp411FallbackTemplate(
			_rtti,
			_verInfo.interfaceVersion.major,
			_verInfo.bulletVersion.major,
			_verInfo.bulletVersion.minor);
		_offsets.sha256 = _module.sha256Lower;
		_hasOffsets = true;
		_isFallbackMode = true;
		_expectedRbVft = _module.baseAddress + _rtti.rvaRigidBodyVftable;
		_expectedBoneVft = _module.baseAddress + _rtti.rvaSkyrimBoneVftable;
		_expectedD6s2Vfts.clear();
		for (auto rva : _rtti.rvaD6Spring2Vftables) {
			_expectedD6s2Vfts.push_back(_module.baseAddress + rva);
		}
		_fbMinBones = _config.minFallbackBones;
		_fbMinCsts = _config.minFallbackConstraints;
		_fbNonEmptyFrames = 0;
		_fbSeenRigidBodies = 0;
		_fbWarnedWait = false;

		_state = BackendState::kVerifyingFallback;
		_reason = "Running read-only RTTI closed-loop self-check before enabling writes";
		_ready.store(false, std::memory_order_release);
		_fallbackPhase.store(1, std::memory_order_release);
		_iface->addListener(static_cast<RE::BSTEventSink<hdt::PreStepEvent>*>(this));
		_listenerAttached = true;
		logger::info("[Backend] [Fallback] Attached read-only probe (rtti=[{}], need bones>={}, csts>={})",
			FormatRttiSummary(_rtti), _fbMinBones, _fbMinCsts);
	}

	void ProbeBackend::OnDataLoaded()
	{
		std::scoped_lock lk(_mutex);
		if (!_module.loaded && !_iface) {
			_state = BackendState::kFsmpNotLoaded;
			_reason = "hdtsmp64.dll is not loaded (no PluginInterface received)";
			logger::warn("[Backend] {}", _reason);
		} else if (_module.loaded && !_iface) {
			if (!_hasOffsets && !_rtti.scanned) {
				_rtti = ScanFsmpRttiVftables(_module.baseAddress, _module.sizeOfImage);
			}
			if (!_hasOffsets) {
				_state = BackendState::kUnsupportedHash;
				_reason = "No exact SHA-256 profile and no hdtsmp64 PluginInterface message received";
				logger::warn("[Backend] {} (msgListenerOk={}, rtti=[{}])",
					_reason, _msgListenerOk, FormatRttiSummary(_rtti));
			} else {
				logger::warn("[Backend] kDataLoaded reached without receiving hdtsmp64 PluginInterface message (msgListenerOk={})",
					_msgListenerOk);
			}
		}
	}

	void ProbeBackend::OnPreLoadGame()
	{
		_inLoadTransition.store(true, std::memory_order_release);
		_captureRequested.store(false, std::memory_order_release);
		_dumpRequested.store(false, std::memory_order_release);
		_autoCapturePending.store(false, std::memory_order_release);
		{
			std::scoped_lock lk(_writeMutex);
			_pendingRestoreActors.clear();
			_hasPendingRestore.store(false, std::memory_order_release);
			_restoreAllRequested.store(false, std::memory_order_release);
		}
		_clearOriginalsRequested.store(true, std::memory_order_release);
	}

	void ProbeBackend::OnPostLoadGame()
	{
		RefreshPlayerRootsFromMainThread();
		const auto nowStep = _preStepCount.load(std::memory_order_relaxed);
		_autoCaptureTargetStep.store(nowStep + kAutoCaptureDelaySteps, std::memory_order_release);
		_autoCapturePending.store(true, std::memory_order_release);
		_dumpRequested.store(false, std::memory_order_release);
		_inLoadTransition.store(false, std::memory_order_release);
		logger::info("[Backend] PostLoadGame: queued delayed snapshot at step>={} (player3p=0x{:X} player1p=0x{:X})",
			nowStep + kAutoCaptureDelaySteps,
			_playerRoot3p.load(std::memory_order_relaxed),
			_playerRoot1p.load(std::memory_order_relaxed));
	}

	void ProbeBackend::RefreshPlayerRootsFromMainThread()
	{
		std::array<std::uint64_t, 6> cands{};
		std::uint32_t                pid = 0x14;
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			pid = player->GetFormID();
			auto* n3 = player->Get3D(false);
			auto* n1 = player->Get3D(true);
			cands[0] = reinterpret_cast<std::uintptr_t>(n3);
			cands[1] = reinterpret_cast<std::uintptr_t>(n1);
			if (n3) {
				if (auto* npc = n3->GetObjectByName("NPC")) cands[2] = reinterpret_cast<std::uintptr_t>(npc);
				if (auto* root = n3->GetObjectByName("NPC Root [Root]")) cands[3] = reinterpret_cast<std::uintptr_t>(root);
			}
			if (n1) {
				if (auto* npc = n1->GetObjectByName("NPC")) cands[4] = reinterpret_cast<std::uintptr_t>(npc);
				if (auto* root = n1->GetObjectByName("NPC Root [Root]")) cands[5] = reinterpret_cast<std::uintptr_t>(root);
			}
		}
		_playerFormId.store(pid, std::memory_order_release);
		_playerRoot3p.store(cands[0], std::memory_order_release);
		_playerRoot1p.store(cands[1], std::memory_order_release);
		for (std::size_t i = 0; i < cands.size(); ++i) {
			_playerNodeCandidates[i].store(cands[i], std::memory_order_release);
		}
	}

	void ProbeBackend::SetGlobalEnabled(bool a_enabled)
	{
		_globalEnabled.store(a_enabled, std::memory_order_release);
	}

	bool ProbeBackend::GetGlobalEnabled() const
	{
		return _globalEnabled.load(std::memory_order_acquire);
	}

	void ProbeBackend::PruneEmptyActorLocked(std::uint32_t a_actorFormId)
	{
		auto it = _writeState.actors.find(a_actorFormId);
		if (it != _writeState.actors.end() &&
			it->second.bones.empty() &&
			it->second.constraints.empty() &&
			it->second.presetWeights.empty()) {
			_writeState.actors.erase(it);
		}
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
	}

	std::int32_t ProbeBackend::SetBoneOverride(std::uint32_t a_actorFormId, std::string_view a_boneName, const BoneParamValues& a_params)
	{
		if (a_actorFormId == 0 || a_boneName.empty() || a_params.fieldMask == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		auto&            dst = _writeState.actors[a_actorFormId].bones[std::string(a_boneName)];
		MergeBoneParams(dst, a_params);
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
		_writeGen.fetch_add(1, std::memory_order_release);
		return _ready.load(std::memory_order_acquire) ? FDP_OK : FDP_ERR_NOT_READY;
	}

	std::int32_t ProbeBackend::ClearBoneOverride(std::uint32_t a_actorFormId, std::string_view a_boneName)
	{
		if (a_actorFormId == 0 || a_boneName.empty()) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		auto             it = _writeState.actors.find(a_actorFormId);
		if (it == _writeState.actors.end()) return FDP_ERR_NOT_FOUND;
		const auto erased = it->second.bones.erase(std::string(a_boneName));
		PruneEmptyActorLocked(a_actorFormId);
		if (erased > 0) _writeGen.fetch_add(1, std::memory_order_release);
		return erased > 0 ? FDP_OK : FDP_ERR_NOT_FOUND;
	}

	std::int32_t ProbeBackend::SetConstraintOverride(
		std::uint32_t                a_actorFormId,
		std::string_view             a_boneA,
		std::string_view             a_boneB,
		const ConstraintParamValues& a_params)
	{
		if (a_actorFormId == 0 || a_boneA.empty() || a_boneB.empty() || a_params.fieldMask == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		const auto       key = MakeUnorderedBonePairKey(a_boneA, a_boneB);
		auto&            dst = _writeState.actors[a_actorFormId].constraints[key];
		MergeConstraintParams(dst, a_params);
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
		_writeGen.fetch_add(1, std::memory_order_release);
		return _ready.load(std::memory_order_acquire) ? FDP_OK : FDP_ERR_NOT_READY;
	}

	std::int32_t ProbeBackend::ClearConstraintOverride(std::uint32_t a_actorFormId, std::string_view a_boneA, std::string_view a_boneB)
	{
		if (a_actorFormId == 0 || a_boneA.empty() || a_boneB.empty()) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		auto             it = _writeState.actors.find(a_actorFormId);
		if (it == _writeState.actors.end()) return FDP_ERR_NOT_FOUND;
		const auto erased = it->second.constraints.erase(MakeUnorderedBonePairKey(a_boneA, a_boneB));
		PruneEmptyActorLocked(a_actorFormId);
		if (erased > 0) _writeGen.fetch_add(1, std::memory_order_release);
		return erased > 0 ? FDP_OK : FDP_ERR_NOT_FOUND;
	}

	std::int32_t ProbeBackend::CreatePresetFromXmlFiles(
		const std::vector<std::string>& a_paths,
		const std::vector<float>&       a_positions,
		std::uint32_t&                  a_outHandle,
		PresetSummary*                  a_outSummary,
		std::string*                    a_outErr)
	{
		a_outHandle = 0;
		if (a_paths.size() < 2) {
			if (a_outErr) *a_outErr = "At least 2 XML files are required";
			return FDP_ERR_INVALID_ARG;
		}

		auto        preset = std::make_shared<AnchorPreset>();
		std::string err;
		if (!BuildAnchorPresetFromFiles(a_paths, a_positions, *preset, &err)) {
			if (a_outErr) *a_outErr = err;
			logger::warn("[Preset] Failed to load preset: {}", err);
			return (err.find("Failed to open") != std::string::npos) ? FDP_ERR_IO : FDP_ERR_PARSE;
		}

		std::uint32_t handle = 0;
		{
			std::scoped_lock lk(_writeMutex);
			handle = _nextPresetHandle++;
			if (handle == 0) handle = _nextPresetHandle++;
			_writeState.presets.emplace(handle, preset);
			_statActivePresets.store(static_cast<std::uint32_t>(_writeState.presets.size()), std::memory_order_relaxed);
			_writeGen.fetch_add(1, std::memory_order_release);
		}
		a_outHandle = handle;
		if (a_outSummary) {
			*a_outSummary = MakeSummary(handle, *preset);
		}
		logger::info("[Preset] Created handle={} anchors={} diffBones={} diffCsts={} refFrameMismatch={}",
			handle, preset->positions.size(), preset->boneTracks.size(),
			preset->constraintTracks.size(), preset->refFrameMismatchCount);
		for (const auto& w : preset->warnings) {
			logger::warn("[Preset]   {}", w);
		}
		return FDP_OK;
	}

	std::int32_t ProbeBackend::DestroyPreset(std::uint32_t a_presetHandle)
	{
		if (a_presetHandle == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		if (_writeState.presets.erase(a_presetHandle) == 0) return FDP_ERR_NOT_FOUND;

		for (auto it = _writeState.actors.begin(); it != _writeState.actors.end();) {
			it->second.presetWeights.erase(a_presetHandle);
			if (it->second.bones.empty() && it->second.constraints.empty() && it->second.presetWeights.empty()) {
				it = _writeState.actors.erase(it);
			} else {
				++it;
			}
		}
		if (_writeState.pingPong.presetHandle == a_presetHandle) {
			_writeState.pingPong.enabled = false;
			_writeState.pingPong.presetHandle = 0;
		}
		_statActivePresets.store(static_cast<std::uint32_t>(_writeState.presets.size()), std::memory_order_relaxed);
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
		_writeGen.fetch_add(1, std::memory_order_release);
		logger::info("[Preset] Destroyed handle={}", a_presetHandle);
		return FDP_OK;
	}

	std::vector<PresetSummary> ProbeBackend::ListPresets() const
	{
		std::scoped_lock           lk(_writeMutex);
		std::vector<PresetSummary> out;
		out.reserve(_writeState.presets.size());
		for (const auto& [h, p] : _writeState.presets) {
			out.push_back(MakeSummary(h, *p));
		}
		return out;
	}

	std::int32_t ProbeBackend::SetActorPresetWeight(std::uint32_t a_actorFormId, std::uint32_t a_presetHandle, float a_t)
	{
		if (a_actorFormId == 0 || a_presetHandle == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		if (!_writeState.presets.contains(a_presetHandle)) return FDP_ERR_NOT_FOUND;
		const float clamped = ClampFinite(a_t, -10.0f, 10.0f, 0.0f);
		_writeState.actors[a_actorFormId].presetWeights[a_presetHandle] = clamped;
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
		_writeGen.fetch_add(1, std::memory_order_release);
		return _ready.load(std::memory_order_acquire) ? FDP_OK : FDP_ERR_NOT_READY;
	}

	std::int32_t ProbeBackend::ClearActorPreset(std::uint32_t a_actorFormId, std::uint32_t a_presetHandle)
	{
		if (a_actorFormId == 0 || a_presetHandle == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		auto             it = _writeState.actors.find(a_actorFormId);
		if (it == _writeState.actors.end()) return FDP_ERR_NOT_FOUND;
		const auto erased = it->second.presetWeights.erase(a_presetHandle);
		PruneEmptyActorLocked(a_actorFormId);
		if (erased > 0) _writeGen.fetch_add(1, std::memory_order_release);
		return erased > 0 ? FDP_OK : FDP_ERR_NOT_FOUND;
	}

	std::int32_t ProbeBackend::ClearActorAll(std::uint32_t a_actorFormId, bool a_restoreOriginals)
	{
		if (a_actorFormId == 0) return FDP_ERR_INVALID_ARG;
		std::scoped_lock lk(_writeMutex);
		_writeState.actors.erase(a_actorFormId);
		if (_writeState.pingPong.actorFormId == a_actorFormId) {
			_writeState.pingPong.enabled = false;
		}
		if (a_restoreOriginals) {
			_pendingRestoreActors.insert(a_actorFormId);
			_hasPendingRestore.store(true, std::memory_order_release);
		}
		_statActiveActors.store(static_cast<std::uint32_t>(_writeState.actors.size()), std::memory_order_relaxed);
		_writeGen.fetch_add(1, std::memory_order_release);
		return FDP_OK;
	}

	void ProbeBackend::RestoreAllOriginals()
	{
		{
			std::scoped_lock lk(_writeMutex);
			_writeState.actors.clear();
			_writeState.pingPong.enabled = false;
			_pendingRestoreActors.clear();
			_hasPendingRestore.store(false, std::memory_order_release);
			_restoreAllRequested.store(true, std::memory_order_release);
			_statActiveActors.store(0, std::memory_order_relaxed);
			_writeGen.fetch_add(1, std::memory_order_release);
		}
	}

	void ProbeBackend::SetPingPongConfig(const PingPongConfig& a_cfg)
	{
		std::scoped_lock lk(_writeMutex);
		_writeState.pingPong = a_cfg;
		_writeGen.fetch_add(1, std::memory_order_release);
	}

	PingPongConfig ProbeBackend::GetPingPongConfig() const
	{
		std::scoped_lock lk(_writeMutex);
		return _writeState.pingPong;
	}

	void ProbeBackend::RequestCapture(bool a_dumpToLog)
	{
		if (a_dumpToLog) _dumpRequested.store(true, std::memory_order_release);
		_captureRequested.store(true, std::memory_order_release);
	}

	void ProbeBackend::ApplyWritesOnWorker(
		const hdt::PreStepEvent&                 a_event,
		std::uint64_t                            a_frame,
		std::uint32_t                            a_playerFormId,
		const std::array<std::uint64_t, 6>&      a_playerNodes,
		bool                                     a_globalEnabled,
		bool                                     a_restoreAll,
		const std::unordered_set<std::uint32_t>& a_restoreActors)
	{
		const auto& o = _offsets;
		const auto  rbVft = _expectedRbVft;
		const auto  boneVft = _expectedBoneVft;
		const auto  count = a_event.objects.size;
		auto* const arr = a_event.objects.data;
		if (count <= 0 || !arr || count > 65536) return;

		// Advance UI ping-pong driver if enabled and valid.
		const auto& pp = _workerState.pingPong;
		if (a_globalEnabled && pp.enabled && pp.actorFormId != 0 && pp.presetHandle != 0 &&
			_workerState.presets.contains(pp.presetHandle)) {
			if (pp.presetHandle != _ppLastPreset || pp.actorFormId != _ppLastActor) {
				_ppLastPreset = pp.presetHandle;
				_ppLastActor = pp.actorFormId;
				_ppT = 0.0f;
				_ppDir = 1.0f;
				_ppHoldTimer = 0.0f;
			}
			const float dt = ClampFinite(a_event.timeStep, 0.0f, 0.1f, 0.016f);
			if (_ppHoldTimer > 0.0f) {
				_ppHoldTimer -= dt;
			} else {
				const float spd = ClampFinite(pp.speed, 0.01f, 5.0f, 0.35f);
				_ppT += _ppDir * spd * dt;
				if (_ppT >= 1.0f) {
					_ppT = 1.0f;
					_ppDir = -1.0f;
					_ppHoldTimer = ClampFinite(pp.holdSec, 0.0f, 10.0f, 0.4f);
				} else if (_ppT <= 0.0f) {
					_ppT = 0.0f;
					_ppDir = 1.0f;
					_ppHoldTimer = ClampFinite(pp.holdSec, 0.0f, 10.0f, 0.4f);
				}
			}
			_workerState.actors[pp.actorFormId].presetWeights[pp.presetHandle] = _ppT;
			_statPingPongT.store(_ppT, std::memory_order_relaxed);
		}

		// Frame-local skeleton -> actorFormId cache (zero cross-frame bare pointer caching).
		std::array<std::pair<std::uintptr_t, std::uint32_t>, 64> skelCache{};
		std::size_t                                              skelCacheLen = 0;
		auto resolveActorId = [&](std::uintptr_t a_skelPtr) -> std::uint32_t {
			if (!a_skelPtr) return 0;
			for (std::size_t i = 0; i < skelCacheLen; ++i) {
				if (skelCache[i].first == a_skelPtr) return skelCache[i].second;
			}
			const auto fid = CheckSkeletonOwner(a_skelPtr, a_playerFormId, a_playerNodes).actorFormId;
			if (skelCacheLen < skelCache.size()) skelCache[skelCacheLen++] = { a_skelPtr, fid };
			return fid;
		};

		auto resolveBoneFromRb = [&](std::uintptr_t a_rb, std::string& a_outName, std::uintptr_t& a_outSkel) -> bool {
			if (!IsPlausibleUserPtr(a_rb)) return false;
			if (rbVft && ReadAt<std::uintptr_t>(a_rb, 0) != rbVft) return false;
			const auto userPtr = ReadAt<std::uintptr_t>(a_rb, o.offColUserObjectPtr);
			if (!IsPlausibleUserPtr(userPtr)) return false;
			if (boneVft && ReadAt<std::uintptr_t>(userPtr, 0) != boneVft) return false;
			a_outName = ReadFixedStringSafe(userPtr, o.offBoneName);
			a_outSkel = ReadAt<std::uintptr_t>(userPtr, o.offSkyrimBoneSkeleton);
			return !a_outName.empty();
		};

		auto shouldRestoreActor = [&](std::uint32_t a_fid) -> bool {
			return a_restoreAll || a_restoreActors.contains(a_fid);
		};

		// Detach originals scheduled for restore before iterating so a same-frame
		// restore + new override (e.g. OpenPapyrus back-to-back native calls) restores
		// untouched fields/bones, applies the new override without a 1-frame snap-back,
		// and preserves fresh original backups for the newly written parameters.
		std::unordered_map<std::uint32_t, std::unordered_map<std::string, SavedBoneOrig>> restoreOrigBones;
		std::unordered_map<std::uint32_t, std::unordered_map<std::string, SavedCstOrig>>  restoreOrigCsts;
		if (a_restoreAll) {
			restoreOrigBones = std::move(_origBones);
			restoreOrigCsts = std::move(_origCsts);
			_origBones.clear();
			_origCsts.clear();
		} else {
			for (auto fid : a_restoreActors) {
				if (auto bit = _origBones.find(fid); bit != _origBones.end()) {
					restoreOrigBones.emplace(fid, std::move(bit->second));
					_origBones.erase(bit);
				}
				if (auto cit = _origCsts.find(fid); cit != _origCsts.end()) {
					restoreOrigCsts.emplace(fid, std::move(cit->second));
					_origCsts.erase(cit);
				}
			}
		}

		std::unordered_set<std::uintptr_t> seenCsts;
		std::int32_t                       appliedBones = 0;
		std::int32_t                       appliedCsts = 0;

		for (std::int32_t i = 0; i < count; ++i) {
			const auto col = reinterpret_cast<std::uintptr_t>(arr[i]);
			if (!IsPlausibleUserPtr(col)) continue;
			if (ReadAt<std::int32_t>(col, o.offColInternalType) != 2) continue;
			if (rbVft && ReadAt<std::uintptr_t>(col, 0) != rbVft) continue;

			const auto bonePtr = ReadAt<std::uintptr_t>(col, o.offColUserObjectPtr);
			if (!IsPlausibleUserPtr(bonePtr)) continue;
			if (boneVft && ReadAt<std::uintptr_t>(bonePtr, 0) != boneVft) continue;

			const auto skelPtr = ReadAt<std::uintptr_t>(bonePtr, o.offSkyrimBoneSkeleton);
			const auto fid = resolveActorId(skelPtr);
			if (fid == 0) continue;

			const bool             doRestore = shouldRestoreActor(fid);
			const ActorWriteState* actorCfg = nullptr;
			if (a_globalEnabled) {
				if (auto it = _workerState.actors.find(fid); it != _workerState.actors.end()) {
					actorCfg = &it->second;
				}
			}
			if (!doRestore && !actorCfg) continue;

			const auto boneName = ReadFixedStringSafe(bonePtr, o.offBoneName);
			if (boneName.empty()) continue;

			// 1. Bone writes / restore
			bool boneTouched = false;
			if (doRestore) {
				if (auto ait = restoreOrigBones.find(fid); ait != restoreOrigBones.end()) {
					if (auto bit = ait->second.find(boneName); bit != ait->second.end()) {
						WriteAt<float>(bonePtr, o.offBoneGravityFactor, bit->second.gravityFactor);
						WriteAt<float>(col, o.offRbLinearDamping, bit->second.linDamping);
						WriteAt<float>(col, o.offRbAngularDamping, bit->second.angDamping);
						boneTouched = true;
					}
				}
			}
			if (actorCfg && (ReadAt<std::uint32_t>(col, o.offColFlags) & 3u) == 0u) {
				BoneParamValues merged{};
				for (const auto& [ph, wt] : actorCfg->presetWeights) {
					if (auto pit = _workerState.presets.find(ph); pit != _workerState.presets.end()) {
						BoneParamValues pv{};
						if (pit->second->EvaluateBone(boneName, wt, pv)) {
							MergeBoneParams(merged, pv);
						}
					}
				}
				if (auto oit = actorCfg->bones.find(boneName); oit != actorCfg->bones.end()) {
					MergeBoneParams(merged, oit->second);
				}
				if (merged.fieldMask != 0) {
					auto& origMap = _origBones[fid];
					if (!origMap.contains(boneName)) {
						SavedBoneOrig orig{};
						orig.gravityFactor = ReadAt<float>(bonePtr, o.offBoneGravityFactor);
						orig.linDamping = ReadAt<float>(col, o.offRbLinearDamping);
						orig.angDamping = ReadAt<float>(col, o.offRbAngularDamping);
						origMap.emplace(boneName, orig);
					}
					if (merged.fieldMask & kBoneMaskGravity) {
						WriteAt<float>(bonePtr, o.offBoneGravityFactor, ClampFinite(merged.gravityFactor, -10.0f, 10.0f, 1.0f));
					}
					if (merged.fieldMask & kBoneMaskLinDamp) {
						WriteAt<float>(col, o.offRbLinearDamping, ClampFinite(merged.linDamping, 0.0f, 0.999f, 0.0f));
					}
					if (merged.fieldMask & kBoneMaskAngDamp) {
						WriteAt<float>(col, o.offRbAngularDamping, ClampFinite(merged.angDamping, 0.0f, 0.999f, 0.0f));
					}
					boneTouched = true;
				}
			}
			if (boneTouched) ++appliedBones;

			// 2. Constraint writes / restore
			const auto cCount = ReadAt<std::int32_t>(col, o.offRbConstraintRefsSize);
			const auto cData = ReadAt<std::uintptr_t>(col, o.offRbConstraintRefsData);
			if (cCount <= 0 || cCount > 256 || !IsPlausibleUserPtr(cData)) continue;

			const auto* cArr = reinterpret_cast<const std::uintptr_t*>(cData);
			for (std::int32_t ci = 0; ci < cCount; ++ci) {
				const auto cPtr = cArr[ci];
				if (!IsPlausibleUserPtr(cPtr) || !seenCsts.insert(cPtr).second) continue;
				if (ReadAt<std::int32_t>(cPtr, o.offCstObjectType) != o.cstTypeD6Spring2) continue;
				if (!_expectedD6s2Vfts.empty() && !IsExpectedD6s2Vft(ReadAt<std::uintptr_t>(cPtr, 0))) continue;

				std::string    nameA, nameB;
				std::uintptr_t skelA = 0, skelB = 0;
				resolveBoneFromRb(ReadAt<std::uintptr_t>(cPtr, o.offCstRbA), nameA, skelA);
				resolveBoneFromRb(ReadAt<std::uintptr_t>(cPtr, o.offCstRbB), nameB, skelB);
				if (nameA.empty() || nameB.empty()) continue;

				const auto cFid = resolveActorId(skelA ? skelA : (skelB ? skelB : skelPtr));
				if (cFid == 0) continue;

				const bool             cRestore = shouldRestoreActor(cFid);
				const ActorWriteState* cActorCfg = nullptr;
				if (a_globalEnabled) {
					if (auto it = _workerState.actors.find(cFid); it != _workerState.actors.end()) {
						cActorCfg = &it->second;
					}
				}
				if (!cRestore && !cActorCfg) continue;

				const auto cKey = MakeUnorderedBonePairKey(nameA, nameB);
				bool       cstTouched = false;

				if (cRestore) {
					if (auto ait = restoreOrigCsts.find(cFid); ait != restoreOrigCsts.end()) {
						if (auto cit = ait->second.find(cKey); cit != ait->second.end()) {
							const auto& v = cit->second;
							for (std::uint32_t ax = 0; ax < 3; ++ax) {
								WriteAt<float>(cPtr, o.offLinLowerLimit + ax * 4, v.linLo[ax]);
								WriteAt<float>(cPtr, o.offLinUpperLimit + ax * 4, v.linHi[ax]);
								WriteAt<float>(cPtr, o.offLinStiffness + ax * 4, v.linStiff[ax]);
								WriteAt<float>(cPtr, o.offLinDamping + ax * 4, v.linDamp[ax]);
								WriteAt<float>(cPtr, o.offLinEquilibrium + ax * 4, v.linEq[ax]);
								const auto ab = o.offAngLimitsBase + ax * o.offAngLimitsStride;
								WriteAt<float>(cPtr, ab + o.offAngLoLimit, v.angLo[ax]);
								WriteAt<float>(cPtr, ab + o.offAngHiLimit, v.angHi[ax]);
								WriteAt<float>(cPtr, ab + o.offAngStiffness, v.angStiff[ax]);
								WriteAt<float>(cPtr, ab + o.offAngDamping, v.angDamp[ax]);
								WriteAt<float>(cPtr, ab + o.offAngEquilibrium, v.angEq[ax]);
							}
							cstTouched = true;
						}
					}
				}

				if (!cActorCfg) {
					if (cstTouched) ++appliedCsts;
					continue;
				}

				ConstraintParamValues merged{};
				for (const auto& [ph, wt] : cActorCfg->presetWeights) {
					if (auto pit = _workerState.presets.find(ph); pit != _workerState.presets.end()) {
						ConstraintParamValues cv{};
						if (pit->second->EvaluateConstraint(cKey, wt, cv)) {
							MergeConstraintParams(merged, cv);
						}
					}
				}
				if (auto oit = cActorCfg->constraints.find(cKey); oit != cActorCfg->constraints.end()) {
					MergeConstraintParams(merged, oit->second);
				}
				if (merged.fieldMask == 0) {
					if (cstTouched) ++appliedCsts;
					continue;
				}

				auto& origMap = _origCsts[cFid];
				if (!origMap.contains(cKey)) {
					SavedCstOrig orig{};
					for (std::uint32_t ax = 0; ax < 3; ++ax) {
						orig.linLo[ax] = ReadAt<float>(cPtr, o.offLinLowerLimit + ax * 4);
						orig.linHi[ax] = ReadAt<float>(cPtr, o.offLinUpperLimit + ax * 4);
						orig.linStiff[ax] = ReadAt<float>(cPtr, o.offLinStiffness + ax * 4);
						orig.linDamp[ax] = ReadAt<float>(cPtr, o.offLinDamping + ax * 4);
						orig.linEq[ax] = ReadAt<float>(cPtr, o.offLinEquilibrium + ax * 4);
						const auto ab = o.offAngLimitsBase + ax * o.offAngLimitsStride;
						orig.angLo[ax] = ReadAt<float>(cPtr, ab + o.offAngLoLimit);
						orig.angHi[ax] = ReadAt<float>(cPtr, ab + o.offAngHiLimit);
						orig.angStiff[ax] = ReadAt<float>(cPtr, ab + o.offAngStiffness);
						orig.angDamp[ax] = ReadAt<float>(cPtr, ab + o.offAngDamping);
						orig.angEq[ax] = ReadAt<float>(cPtr, ab + o.offAngEquilibrium);
					}
					origMap.emplace(cKey, orig);
				}

				for (std::uint32_t ax = 0; ax < 3; ++ax) {
					if ((merged.fieldMask & (kCstMaskLinLo | kCstMaskLinHi)) == (kCstMaskLinLo | kCstMaskLinHi)) {
						const float lo = ClampFinite(merged.linLo[ax], -100.0f, 100.0f, 0.0f);
						const float hi = std::max(lo, ClampFinite(merged.linHi[ax], -100.0f, 100.0f, lo));
						WriteAt<float>(cPtr, o.offLinLowerLimit + ax * 4, lo);
						WriteAt<float>(cPtr, o.offLinUpperLimit + ax * 4, hi);
					} else {
						if (merged.fieldMask & kCstMaskLinLo) WriteAt<float>(cPtr, o.offLinLowerLimit + ax * 4, ClampFinite(merged.linLo[ax], -100.0f, 100.0f, 0.0f));
						if (merged.fieldMask & kCstMaskLinHi) WriteAt<float>(cPtr, o.offLinUpperLimit + ax * 4, ClampFinite(merged.linHi[ax], -100.0f, 100.0f, 0.0f));
					}
					if (merged.fieldMask & kCstMaskLinStiff) WriteAt<float>(cPtr, o.offLinStiffness + ax * 4, ClampFinite(merged.linStiff[ax], 0.0f, 50000.0f, 0.0f));
					if (merged.fieldMask & kCstMaskLinDamp) WriteAt<float>(cPtr, o.offLinDamping + ax * 4, ClampFinite(merged.linDamp[ax], 0.0f, 10000.0f, 0.0f));
					if (merged.fieldMask & kCstMaskLinEq) WriteAt<float>(cPtr, o.offLinEquilibrium + ax * 4, ClampFinite(merged.linEq[ax], -100.0f, 100.0f, 0.0f));

					const auto ab = o.offAngLimitsBase + ax * o.offAngLimitsStride;
					if ((merged.fieldMask & (kCstMaskAngLo | kCstMaskAngHi)) == (kCstMaskAngLo | kCstMaskAngHi)) {
						const float lo = ClampFinite(merged.angLo[ax], -6.283f, 6.283f, 0.0f);
						const float hi = std::max(lo, ClampFinite(merged.angHi[ax], -6.283f, 6.283f, lo));
						WriteAt<float>(cPtr, ab + o.offAngLoLimit, lo);
						WriteAt<float>(cPtr, ab + o.offAngHiLimit, hi);
					} else {
						if (merged.fieldMask & kCstMaskAngLo) WriteAt<float>(cPtr, ab + o.offAngLoLimit, ClampFinite(merged.angLo[ax], -6.283f, 6.283f, 0.0f));
						if (merged.fieldMask & kCstMaskAngHi) WriteAt<float>(cPtr, ab + o.offAngHiLimit, ClampFinite(merged.angHi[ax], -6.283f, 6.283f, 0.0f));
					}
					if (merged.fieldMask & kCstMaskAngStiff) WriteAt<float>(cPtr, ab + o.offAngStiffness, ClampFinite(merged.angStiff[ax], 0.0f, 50000.0f, 0.0f));
					if (merged.fieldMask & kCstMaskAngDamp) WriteAt<float>(cPtr, ab + o.offAngDamping, ClampFinite(merged.angDamp[ax], 0.0f, 10000.0f, 0.0f));
					if (merged.fieldMask & kCstMaskAngEq) WriteAt<float>(cPtr, ab + o.offAngEquilibrium, ClampFinite(merged.angEq[ax], -6.283f, 6.283f, 0.0f));
				}
				++appliedCsts;
			}
		}

		if (a_restoreAll) {
			logger::info("[Write] Restored ALL originals on step={} (bones={} csts={})", a_frame, appliedBones, appliedCsts);
		} else if (!a_restoreActors.empty()) {
			logger::info("[Write] Restored {} actor(s) on step={} (bones={} csts={})",
				a_restoreActors.size(), a_frame, appliedBones, appliedCsts);
		}

		_statAppliedBones.store(appliedBones, std::memory_order_relaxed);
		_statAppliedCsts.store(appliedCsts, std::memory_order_relaxed);
		_statLastWriteFrame.store(a_frame, std::memory_order_relaxed);
		_statOrigBones.store(CountNestedBones(_origBones), std::memory_order_relaxed);
		_statOrigCsts.store(CountNestedBones(_origCsts), std::memory_order_relaxed);
	}

	bool ProbeBackend::IsExpectedD6s2Vft(std::uintptr_t a_vft) const noexcept
	{
		for (auto v : _expectedD6s2Vfts) {
			if (v == a_vft) return true;
		}
		return false;
	}

	void ProbeBackend::FailFallback(const std::string& a_reason)
	{
		_ready.store(false, std::memory_order_release);
		_fallbackPhase.store(3, std::memory_order_release);
		{
			std::scoped_lock lk(_mutex);
			_state = BackendState::kFallbackFailed;
			_offsets.source = "rtti-fallback-failed";
			_reason = "Fallback self-check failed: " + a_reason + " (writes disabled)";
		}
		logger::error("[Backend] [Fallback] FAILED: {} (permanently staying inactive / no writes performed)", a_reason);
	}

	void ProbeBackend::RunFallbackSelfCheckOnWorker(const hdt::PreStepEvent& a_event, std::uint64_t a_frame)
	{
		const auto& o = _offsets;
		const auto  count = a_event.objects.size;
		const auto  arrAddr = reinterpret_cast<std::uintptr_t>(a_event.objects.data);
		if (count == 0) return;
		if (count < 0 || count > 65536 || !IsPlausibleUserPtr(arrAddr)) {
			FailFallback("invalid PreStepEvent.objects array");
			return;
		}

		++_fbNonEmptyFrames;
		const auto rbVft = _expectedRbVft;
		const auto boneVft = _expectedBoneVft;

		std::array<std::uint64_t, 6> playerNodes{};
		for (std::size_t i = 0; i < playerNodes.size(); ++i) {
			playerNodes[i] = _playerNodeCandidates[i].load(std::memory_order_acquire);
		}

		std::int32_t                       validBones = 0;
		std::int32_t                       validCsts = 0;
		std::int32_t                       validOwnerBones = 0;
		std::int32_t                       validSkelNames = 0;
		std::unordered_set<std::uintptr_t> seenCsts;
		char                               strBuf[256]{};

		for (std::int32_t i = 0; i < count; ++i) {
			std::uintptr_t col = 0;
			if (!SafeReadMemory(arrAddr + static_cast<std::size_t>(i) * sizeof(std::uintptr_t), &col, sizeof(col))) {
				FailFallback("SEH read fault on objects[i]");
				return;
			}
			if (col == 0) continue;
			if (!IsPlausibleUserPtr(col)) {
				FailFallback("implausible collision object pointer");
				return;
			}

			std::uintptr_t vft = 0;
			if (!SafeReadT(col, 0, vft)) {
				FailFallback("SEH read fault on collision object vftable");
				return;
			}
			if (vft != rbVft) continue;

			++_fbSeenRigidBodies;
			std::int32_t internalType = 0;
			if (!SafeReadT(col, o.offColInternalType, internalType) || internalType != 2) {
				FailFallback("btRigidBody internalType != 2 (got " + std::to_string(internalType) + ")");
				return;
			}

			std::uintptr_t bonePtr = 0;
			if (!SafeReadT(col, o.offColUserObjectPtr, bonePtr)) {
				FailFallback("SEH read fault on m_userObjectPointer");
				return;
			}
			if (bonePtr == 0) continue;
			if (!IsPlausibleUserPtr(bonePtr)) {
				FailFallback("implausible m_userObjectPointer");
				return;
			}

			std::uintptr_t bVft = 0;
			if (!SafeReadT(bonePtr, 0, bVft)) {
				FailFallback("SEH read fault on userObject vftable");
				return;
			}
			if (bVft != boneVft) continue;

			// Bidirectional closure 1: SkinnedMeshBone embeds m_rig by value at +offBoneRigidBody.
			if (bonePtr + o.offBoneRigidBody != col) {
				FailFallback("SkyrimBone->m_rig closure mismatch");
				return;
			}

			std::uintptr_t namePtr = 0;
			std::size_t    nameLen = 0;
			if (!SafeReadT(bonePtr, o.offBoneName, namePtr) || !IsPlausibleUserPtr(namePtr) ||
				!SafeReadAsciiString(namePtr, strBuf, sizeof(strBuf), nameLen) || nameLen == 0 || nameLen > 200) {
				FailFallback("SkyrimBone m_name is not a valid printable ASCII string");
				return;
			}

			float grav = 0.0f, ld = 0.0f, ad = 0.0f;
			if (!SafeReadT(bonePtr, o.offBoneGravityFactor, grav) ||
				!SafeReadT(col, o.offRbLinearDamping, ld) ||
				!SafeReadT(col, o.offRbAngularDamping, ad)) {
				FailFallback("SEH read fault on bone gravity/damping");
				return;
			}
			if (!std::isfinite(grav) || std::fabs(grav) > 1000.0f ||
				!std::isfinite(ld) || ld < -0.01f || ld > 10.0f ||
				!std::isfinite(ad) || ad < -0.01f || ad > 10.0f) {
				FailFallback("bone gravity/damping outside plausible bounds");
				return;
			}

			std::uintptr_t nodePtr = 0, skelPtr = 0;
			if (!SafeReadT(bonePtr, o.offSkyrimBoneNode, nodePtr) ||
				!SafeReadT(bonePtr, o.offSkyrimBoneSkeleton, skelPtr)) {
				FailFallback("SEH read fault on SkyrimBone node/skeleton pointers");
				return;
			}
			if (nodePtr != 0) {
				std::uintptr_t nodeVft = 0;
				if (!IsPlausibleUserPtr(nodePtr) || !SafeReadT(nodePtr, 0, nodeVft) || !IsPlausibleUserPtr(nodeVft)) {
					FailFallback("implausible SkyrimBone m_node pointer");
					return;
				}
			}
			if (skelPtr != 0) {
				ProbeSkelPod pod{};
				if (!TryInspectNiNodePod(skelPtr, playerNodes.data(), playerNodes.size(), &pod)) {
					FailFallback("SEH read fault traversing SkyrimBone m_skeleton NiNode");
					return;
				}
				if (pod.actorFormId != 0 || pod.nodeMatch) {
					++validOwnerBones;
				}
				std::size_t snLen = 0;
				if (pod.namePtr != 0 && SafeReadAsciiString(pod.namePtr, strBuf, sizeof(strBuf), snLen) && snLen > 0) {
					++validSkelNames;
				}
			}

			++validBones;

			std::int32_t   cCount = 0;
			std::uintptr_t cData = 0;
			if (!SafeReadT(col, o.offRbConstraintRefsSize, cCount) ||
				!SafeReadT(col, o.offRbConstraintRefsData, cData)) {
				FailFallback("SEH read fault on m_constraintRefs");
				return;
			}
			if (cCount < 0 || cCount > 512) {
				FailFallback("implausible m_constraintRefs.size=" + std::to_string(cCount));
				return;
			}
			if (cCount > 0 && !IsPlausibleUserPtr(cData)) {
				FailFallback("implausible m_constraintRefs.data pointer");
				return;
			}

			for (std::int32_t ci = 0; ci < cCount; ++ci) {
				std::uintptr_t cPtr = 0;
				if (!SafeReadMemory(cData + static_cast<std::size_t>(ci) * sizeof(std::uintptr_t), &cPtr, sizeof(cPtr)) ||
					!IsPlausibleUserPtr(cPtr)) {
					FailFallback("implausible constraint pointer");
					return;
				}

				std::uintptr_t cVft = 0;
				std::int32_t   cType = 0;
				if (!SafeReadT(cPtr, 0, cVft) || !SafeReadT(cPtr, o.offCstObjectType, cType)) {
					FailFallback("SEH read fault on constraint header");
					return;
				}

				// Bidirectional closure 2: constraint references this rigid body as rbA or rbB.
				std::uintptr_t rbA = 0, rbB = 0;
				if (!SafeReadT(cPtr, o.offCstRbA, rbA) || !SafeReadT(cPtr, o.offCstRbB, rbB)) {
					FailFallback("SEH read fault on constraint rbA/rbB");
					return;
				}
				if (rbA != col && rbB != col) {
					FailFallback("constraint rbA/rbB does not reference owning rigid body");
					return;
				}

				const bool isD6Vft = IsExpectedD6s2Vft(cVft);
				if (isD6Vft && cType != o.cstTypeD6Spring2) {
					FailFallback("Generic6DofConstraint vftable has objectType != 12 (got " + std::to_string(cType) + ")");
					return;
				}
				if (cType == o.cstTypeD6Spring2 && !isD6Vft) {
					FailFallback("objectType == 12 constraint does not match resolved RTTI vftable");
					return;
				}
				if (!isD6Vft) continue;
				if (!seenCsts.insert(cPtr).second) continue;

				// Note: in Bullet, lowerLimit > upperLimit is valid (means free axis), so check finiteness only.
				for (std::uint32_t ax = 0; ax < 3; ++ax) {
					float        llo = 0, lhi = 0, lst = 0, lda = 0, leq = 0;
					std::uint8_t len = 0;
					if (!SafeReadT(cPtr, o.offLinLowerLimit + ax * 4, llo) ||
						!SafeReadT(cPtr, o.offLinUpperLimit + ax * 4, lhi) ||
						!SafeReadT(cPtr, o.offLinStiffness + ax * 4, lst) ||
						!SafeReadT(cPtr, o.offLinDamping + ax * 4, lda) ||
						!SafeReadT(cPtr, o.offLinEquilibrium + ax * 4, leq) ||
						!SafeReadT(cPtr, o.offLinEnableSpring + ax, len)) {
						FailFallback("SEH read fault on D6Spring2 linear parameters");
						return;
					}
					if (len > 1u || !std::isfinite(llo) || !std::isfinite(lhi) || !std::isfinite(leq) ||
						!std::isfinite(lst) || lst < -1e-4f || lst > 1e12f ||
						!std::isfinite(lda) || lda < -1e-4f || lda > 1e12f) {
						FailFallback("D6Spring2 linear parameter invariant violation");
						return;
					}

					const auto   ab = o.offAngLimitsBase + ax * o.offAngLimitsStride;
					float        alo = 0, ahi = 0, ast = 0, ada = 0, aeq = 0;
					std::uint8_t aen = 0;
					if (!SafeReadT(cPtr, ab + o.offAngLoLimit, alo) ||
						!SafeReadT(cPtr, ab + o.offAngHiLimit, ahi) ||
						!SafeReadT(cPtr, ab + o.offAngEnableSpring, aen) ||
						!SafeReadT(cPtr, ab + o.offAngStiffness, ast) ||
						!SafeReadT(cPtr, ab + o.offAngDamping, ada) ||
						!SafeReadT(cPtr, ab + o.offAngEquilibrium, aeq)) {
						FailFallback("SEH read fault on D6Spring2 angular parameters");
						return;
					}
					if (aen > 1u || !std::isfinite(alo) || !std::isfinite(ahi) || !std::isfinite(aeq) ||
						!std::isfinite(ast) || ast < -1e-4f || ast > 1e12f ||
						!std::isfinite(ada) || ada < -1e-4f || ada > 1e12f) {
						FailFallback("D6Spring2 angular parameter invariant violation");
						return;
					}
				}

				++validCsts;
			}
		}

		if (validBones >= _fbMinBones && validCsts >= _fbMinCsts && (validOwnerBones >= 1 || validSkelNames >= 1)) {
			char msgBuf[192]{};
			std::snprintf(msgBuf, sizeof(msgBuf),
				"Verified RTTI fallback (step=%llu, bones=%d, csts=%d, owners=%d)",
				static_cast<unsigned long long>(a_frame), validBones, validCsts, validOwnerBones);
			{
				std::scoped_lock lk(_mutex);
				_offsets.source = "rtti-fallback-verified";
				_state = BackendState::kReady;
				_reason = msgBuf;
			}
			_fallbackPhase.store(2, std::memory_order_release);
			_ready.store(true, std::memory_order_release);
			logger::info("[Backend] [Fallback] PASSED: {} — enabling runtime writes", msgBuf);
			return;
		}

		if (_fbSeenRigidBodies >= 20 && validBones == 0 && _fbNonEmptyFrames >= 120) {
			FailFallback("observed btRigidBody objects but 0 valid SkyrimBone matches after 120 frames");
			return;
		}
		if (!_fbWarnedWait && _fbNonEmptyFrames >= 300) {
			_fbWarnedWait = true;
			logger::warn("[Backend] [Fallback] Still waiting for sufficient SMP objects after 300 frames (bones={}/{}, csts={}/{}, owners={})",
				validBones, _fbMinBones, validCsts, _fbMinCsts, validOwnerBones);
		}
	}

	RE::BSEventNotifyControl ProbeBackend::ProcessEvent(
		const hdt::PreStepEvent* a_event,
		RE::BSTEventSource<hdt::PreStepEvent>*)
	{
		const auto frame = _preStepCount.fetch_add(1, std::memory_order_relaxed) + 1;
		if (!a_event || _inLoadTransition.load(std::memory_order_acquire)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto fbPhase = _fallbackPhase.load(std::memory_order_acquire);
		if (fbPhase == 1u) {
			RunFallbackSelfCheckOnWorker(*a_event, frame);
			return RE::BSEventNotifyControl::kContinue;
		}

		if (!_ready.load(std::memory_order_acquire)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		if (_clearOriginalsRequested.exchange(false, std::memory_order_acq_rel)) {
			_origBones.clear();
			_origCsts.clear();
			_statOrigBones.store(0, std::memory_order_relaxed);
			_statOrigCsts.store(0, std::memory_order_relaxed);
		}

		bool                              restoreAll = false;
		std::unordered_set<std::uint32_t> restoreActors;
		const auto                        gen = _writeGen.load(std::memory_order_acquire);
		if (gen != _workerWriteGen ||
			_restoreAllRequested.load(std::memory_order_acquire) ||
			_hasPendingRestore.load(std::memory_order_acquire)) {
			std::scoped_lock lk(_writeMutex);
			const auto       lockedGen = _writeGen.load(std::memory_order_relaxed);
			if (lockedGen != _workerWriteGen) {
				_workerState = _writeState;
				_workerWriteGen = lockedGen;
			}
			restoreAll = _restoreAllRequested.exchange(false, std::memory_order_acq_rel);
			if (_hasPendingRestore.exchange(false, std::memory_order_acq_rel)) {
				restoreActors.swap(_pendingRestoreActors);
			}
		}

		const bool globalOn = _globalEnabled.load(std::memory_order_acquire);
		const bool ppActive = globalOn && _workerState.pingPong.enabled &&
		                      _workerState.pingPong.actorFormId != 0 &&
		                      _workerState.presets.contains(_workerState.pingPong.presetHandle);
		const bool wantWrite = (globalOn && (!_workerState.actors.empty() || ppActive)) ||
		                       restoreAll || !restoreActors.empty();

		bool doCapture = _captureRequested.exchange(false, std::memory_order_acq_rel);
		if (!doCapture && _autoCapturePending.load(std::memory_order_acquire)) {
			const auto targetStep = _autoCaptureTargetStep.load(std::memory_order_acquire);
			if (frame >= targetStep && a_event->objects.size > 0 && a_event->objects.data != nullptr) {
				if (_autoCapturePending.exchange(false, std::memory_order_acq_rel)) {
					doCapture = true;
				}
			}
		}

		if (!wantWrite && !doCapture) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto playerFormId = _playerFormId.load(std::memory_order_acquire);
		std::array<std::uint64_t, 6> playerNodes{};
		for (std::size_t i = 0; i < playerNodes.size(); ++i) {
			playerNodes[i] = _playerNodeCandidates[i].load(std::memory_order_acquire);
		}

		if (wantWrite) {
			ApplyWritesOnWorker(*a_event, frame, playerFormId, playerNodes, globalOn, restoreAll, restoreActors);
		}

		if (!doCapture) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto& o = _offsets;
		const auto  rbVft = _expectedRbVft;
		const auto  boneVft = _expectedBoneVft;

		const auto    nextSeq = _captureSeq.load(std::memory_order_relaxed) + 1;
		ProbeSnapshot snap{};
		snap.captureSeq = nextSeq;
		snap.preStepFrame = frame;
		snap.timeStep = a_event->timeStep;
		snap.totalCollisionObjects = a_event->objects.size;

		const auto  count = a_event->objects.size;
		auto* const arr = a_event->objects.data;
		if (count <= 0 || !arr || count > 65536) {
			{
				std::scoped_lock lk(_snapMutex);
				_latestSnap = std::move(snap);
			}
			_captureSeq.store(nextSeq, std::memory_order_release);
			return RE::BSEventNotifyControl::kContinue;
		}

		auto getOrAddSkeleton = [&](std::uintptr_t a_skelPtr) -> std::size_t {
			for (std::size_t idx = 0; idx < snap.skeletons.size(); ++idx) {
				if (snap.skeletons[idx].ptr == a_skelPtr) return idx;
			}
			const auto   chk = CheckSkeletonOwner(a_skelPtr, playerFormId, playerNodes);
			SkeletonSnap sk{};
			sk.ptr = a_skelPtr;
			sk.nodeName = chk.nodeName;
			sk.actorFormId = chk.actorFormId;
			sk.isPlayerMatched = chk.isPlayerMatched;
			sk.matchSource = chk.matchSource;
			snap.skeletons.push_back(std::move(sk));
			return snap.skeletons.size() - 1;
		};

		std::unordered_set<std::uint64_t> seenConstraints;
		std::size_t                       capturedStatic = 0;
		std::size_t                       capturedDynamic = 0;

		struct RbInfo
		{
			std::string   name;
			std::uint64_t skelPtr{ 0 };
		};

		auto resolveBoneInfoFromRb = [&](std::uintptr_t a_rb) -> RbInfo {
			RbInfo info{};
			if (!IsPlausibleUserPtr(a_rb)) { info.name = "<null>"; return info; }
			if (rbVft && ReadAt<std::uintptr_t>(a_rb, 0) != rbVft) { info.name = "<non-rb>"; return info; }
			const auto userPtr = ReadAt<std::uintptr_t>(a_rb, o.offColUserObjectPtr);
			if (!IsPlausibleUserPtr(userPtr)) { info.name = "<no-user>"; return info; }
			if (boneVft && ReadAt<std::uintptr_t>(userPtr, 0) != boneVft) { info.name = "<non-skyrimbone>"; return info; }
			info.name = ReadFixedStringSafe(userPtr, o.offBoneName);
			if (info.name.empty()) info.name = "<unnamed>";
			info.skelPtr = ReadAt<std::uintptr_t>(userPtr, o.offSkyrimBoneSkeleton);
			return info;
		};

		for (std::int32_t i = 0; i < count; ++i) {
			const auto col = reinterpret_cast<std::uintptr_t>(arr[i]);
			if (!IsPlausibleUserPtr(col)) continue;
			if (ReadAt<std::int32_t>(col, o.offColInternalType) != 2) continue;
			if (rbVft && ReadAt<std::uintptr_t>(col, 0) != rbVft) continue;
			++snap.rigidBodyCount;

			const auto bonePtr = ReadAt<std::uintptr_t>(col, o.offColUserObjectPtr);
			if (!IsPlausibleUserPtr(bonePtr)) continue;
			if (boneVft && ReadAt<std::uintptr_t>(bonePtr, 0) != boneVft) continue;
			++snap.skyrimBoneCount;

			const auto colFlags = ReadAt<std::uint32_t>(col, o.offColFlags);
			const bool isDyn = (colFlags & 3u) == 0u;
			if (isDyn) ++snap.dynamicBoneCount;

			const auto    skelPtr = ReadAt<std::uintptr_t>(bonePtr, o.offSkyrimBoneSkeleton);
			const auto    nodePtr = ReadAt<std::uintptr_t>(bonePtr, o.offSkyrimBoneNode);
			std::uint32_t skelFormId = 0;
			bool          skelIsPlayer = false;
			if (skelPtr) {
				const auto sIdx = getOrAddSkeleton(skelPtr);
				auto&      sk = snap.skeletons[sIdx];
				++sk.boneCount;
				if (isDyn) ++sk.dynamicBoneCount;
				skelFormId = sk.actorFormId;
				skelIsPlayer = sk.isPlayerMatched;
			}

			const auto cCount = ReadAt<std::int32_t>(col, o.offRbConstraintRefsSize);
			const auto cData = ReadAt<std::uintptr_t>(col, o.offRbConstraintRefsData);

			const bool canStoreBone = isDyn ? (capturedDynamic < kMaxCapturedDynamicBones)
			                                : (capturedStatic < kMaxCapturedStaticBones);
			if (canStoreBone) {
				BoneSnap bs{};
				bs.ptr = bonePtr;
				bs.skeletonPtr = skelPtr;
				bs.nodePtr = nodePtr;
				bs.actorFormId = skelFormId;
				bs.name = ReadFixedStringSafe(bonePtr, o.offBoneName);
				bs.colFlags = colFlags;
				bs.activationState = ReadAt<std::int32_t>(col, o.offColActivationState);
				bs.gravityFactor = ReadAt<float>(bonePtr, o.offBoneGravityFactor);
				bs.linDamping = ReadAt<float>(col, o.offRbLinearDamping);
				bs.angDamping = ReadAt<float>(col, o.offRbAngularDamping);
				bs.constraintCount = cCount;
				bs.isDynamic = isDyn;
				bs.isPlayerMatched = skelIsPlayer;
				bs.isAutoRename = IsAutoRenameName(bs.name);
				snap.bones.push_back(std::move(bs));
				if (isDyn) ++capturedDynamic; else ++capturedStatic;
			} else {
				snap.truncated = true;
			}

			if (cCount > 0 && cCount <= 256 && IsPlausibleUserPtr(cData)) {
				const auto* cArr = reinterpret_cast<const std::uintptr_t*>(cData);
				for (std::int32_t ci = 0; ci < cCount; ++ci) {
					const auto cPtr = cArr[ci];
					if (!IsPlausibleUserPtr(cPtr) || !seenConstraints.insert(cPtr).second) continue;
					if (ReadAt<std::int32_t>(cPtr, o.offCstObjectType) != o.cstTypeD6Spring2) continue;
					if (!_expectedD6s2Vfts.empty() && !IsExpectedD6s2Vft(ReadAt<std::uintptr_t>(cPtr, 0))) continue;
					++snap.d6Spring2Count;

					if (snap.constraints.size() < kMaxCapturedConstraints) {
						const auto     infoA = resolveBoneInfoFromRb(ReadAt<std::uintptr_t>(cPtr, o.offCstRbA));
						const auto     infoB = resolveBoneInfoFromRb(ReadAt<std::uintptr_t>(cPtr, o.offCstRbB));
						ConstraintSnap cs{};
						cs.ptr = cPtr;
						cs.boneA = infoA.name;
						cs.boneB = infoB.name;
						cs.skeletonPtr = infoA.skelPtr ? infoA.skelPtr : (infoB.skelPtr ? infoB.skelPtr : skelPtr);
						if (cs.skeletonPtr) {
							const auto sIdx = getOrAddSkeleton(cs.skeletonPtr);
							cs.actorFormId = snap.skeletons[sIdx].actorFormId;
							cs.isPlayerMatched = snap.skeletons[sIdx].isPlayerMatched;
						}
						cs.isAutoRename = IsAutoRenameName(cs.boneA) || IsAutoRenameName(cs.boneB);
						for (std::uint32_t ax = 0; ax < 3; ++ax) {
							cs.linLo[ax] = ReadAt<float>(cPtr, o.offLinLowerLimit + ax * 4);
							cs.linHi[ax] = ReadAt<float>(cPtr, o.offLinUpperLimit + ax * 4);
							cs.linStiff[ax] = ReadAt<float>(cPtr, o.offLinStiffness + ax * 4);
							cs.linDamp[ax] = ReadAt<float>(cPtr, o.offLinDamping + ax * 4);
							cs.linEq[ax] = ReadAt<float>(cPtr, o.offLinEquilibrium + ax * 4);
							cs.linSpring[ax] = ReadAt<std::uint8_t>(cPtr, o.offLinEnableSpring + ax) != 0;
							const auto ab = o.offAngLimitsBase + ax * o.offAngLimitsStride;
							cs.angLo[ax] = ReadAt<float>(cPtr, ab + o.offAngLoLimit);
							cs.angHi[ax] = ReadAt<float>(cPtr, ab + o.offAngHiLimit);
							cs.angSpring[ax] = ReadAt<std::uint8_t>(cPtr, ab + o.offAngEnableSpring) != 0;
							cs.angStiff[ax] = ReadAt<float>(cPtr, ab + o.offAngStiffness);
							cs.angDamp[ax] = ReadAt<float>(cPtr, ab + o.offAngDamping);
							cs.angEq[ax] = ReadAt<float>(cPtr, ab + o.offAngEquilibrium);
						}
						snap.constraints.push_back(std::move(cs));
					} else {
						snap.truncated = true;
					}
				}
			}
		}

		snap.uniqueSkeletonCount = static_cast<std::int32_t>(snap.skeletons.size());
		const bool dump = _dumpRequested.exchange(false, std::memory_order_acq_rel);
		{
			std::scoped_lock lk(_snapMutex);
			_latestSnap = snap;
		}
		_captureSeq.store(nextSeq, std::memory_order_release);
		if (dump) DumpSnapshotToLog(snap);
		return RE::BSEventNotifyControl::kContinue;
	}

	void ProbeBackend::DumpSnapshotToLog(const ProbeSnapshot& a_snap) const
	{
		logger::info("[Probe] seq={} step={} dt={:.4f} cols={} rb={} bones={} dyn={} d6s2={} skels={} trunc={}",
			a_snap.captureSeq, a_snap.preStepFrame, a_snap.timeStep,
			a_snap.totalCollisionObjects, a_snap.rigidBodyCount, a_snap.skyrimBoneCount,
			a_snap.dynamicBoneCount, a_snap.d6Spring2Count, a_snap.uniqueSkeletonCount, a_snap.truncated);

		bool anyPlayerSkel = false;
		for (const auto& sk : a_snap.skeletons) {
			if (sk.isPlayerMatched) anyPlayerSkel = true;
			logger::info("  [Skel] ptr=0x{:X} name='{}' formId={:08X} owner={} bones={} dyn={}",
				sk.ptr, sk.nodeName.empty() ? "<unnamed>" : sk.nodeName, sk.actorFormId,
				sk.matchSource, sk.boneCount, sk.dynamicBoneCount);
		}

		std::size_t printedBones = 0;
		for (const auto& b : a_snap.bones) {
			if (!b.isDynamic || b.isAutoRename || (anyPlayerSkel && !b.isPlayerMatched)) continue;
			logger::info("  [Bone] '{}' formId={:08X} act={} grav={:.3f} ld={:.3f} ad={:.3f} csts={}",
				b.name, b.actorFormId, b.activationState, b.gravityFactor, b.linDamping, b.angDamping, b.constraintCount);
			if (++printedBones >= 32) break;
		}

		std::size_t printedCsts = 0;
		for (const auto& c : a_snap.constraints) {
			if (c.isAutoRename || (anyPlayerSkel && !c.isPlayerMatched)) continue;
			logger::info("  [D6S2] A='{}' B='{}' formId={:08X} angLo=({:.2f},{:.2f},{:.2f}) angHi=({:.2f},{:.2f},{:.2f}) angStiff=({:.1f},{:.1f},{:.1f}) angDamp=({:.1f},{:.1f},{:.1f})",
				c.boneA, c.boneB, c.actorFormId,
				c.angLo[0], c.angLo[1], c.angLo[2], c.angHi[0], c.angHi[1], c.angHi[2],
				c.angStiff[0], c.angStiff[1], c.angStiff[2], c.angDamp[0], c.angDamp[1], c.angDamp[2]);
			if (++printedCsts >= 32) break;
		}
	}

	BackendStatus ProbeBackend::GetStatus() const
	{
		BackendStatus st{};
		{
			std::scoped_lock lk(_mutex);
			st.state = _state;
			st.reason = _reason;
			st.module = _module;
			st.hasInterface = (_iface != nullptr);
			if (_iface) {
				st.ifaceVerRaw[0] = _verInfo.interfaceVersion.major;
				st.ifaceVerRaw[1] = _verInfo.interfaceVersion.minor;
				st.ifaceVerRaw[2] = _verInfo.interfaceVersion.patch;
				st.bulletVerRaw[0] = _verInfo.bulletVersion.major;
				st.bulletVerRaw[1] = _verInfo.bulletVersion.minor;
				st.bulletVerRaw[2] = _verInfo.bulletVersion.patch;
				st.ifaceVersion = std::to_string(st.ifaceVerRaw[0]) + "." + std::to_string(st.ifaceVerRaw[1]) + "." + std::to_string(st.ifaceVerRaw[2]);
				st.bulletVersion = std::to_string(st.bulletVerRaw[0]) + "." + std::to_string(st.bulletVerRaw[1]) + "." + std::to_string(st.bulletVerRaw[2]);
			}
			st.hasOffsets = _hasOffsets;
			st.isFallbackProfile = _isFallbackMode;
			st.fallbackEnabled = _config.allowVerifiedFallback;
			st.rttiSummary = FormatRttiSummary(_rtti);
			if (_hasOffsets) {
				st.offsetLabel = _offsets.label;
				st.offsetSource = _offsets.source;
			}
			st.listenerRegistered = _listenerAttached;
		}
		st.globalEnabled = _globalEnabled.load(std::memory_order_acquire);
		st.preStepCount = _preStepCount.load(std::memory_order_relaxed);
		st.lastCaptureSeq = _captureSeq.load(std::memory_order_relaxed);
		st.capturePending = _captureRequested.load(std::memory_order_relaxed) ||
		                    _autoCapturePending.load(std::memory_order_relaxed);
		st.playerRoot3p = _playerRoot3p.load(std::memory_order_relaxed);
		st.playerRoot1p = _playerRoot1p.load(std::memory_order_relaxed);
		st.writeStats.pingPongT = _statPingPongT.load(std::memory_order_relaxed);
		st.writeStats.activeActors = _statActiveActors.load(std::memory_order_relaxed);
		st.writeStats.activePresets = _statActivePresets.load(std::memory_order_relaxed);
		st.writeStats.appliedBones = _statAppliedBones.load(std::memory_order_relaxed);
		st.writeStats.appliedConstraints = _statAppliedCsts.load(std::memory_order_relaxed);
		st.writeStats.lastWriteFrame = _statLastWriteFrame.load(std::memory_order_relaxed);
		st.writeStats.savedOriginalsBones = _statOrigBones.load(std::memory_order_relaxed);
		st.writeStats.savedOriginalsConstraints = _statOrigCsts.load(std::memory_order_relaxed);
		return st;
	}

	ProbeSnapshot ProbeBackend::GetLatestSnapshot() const
	{
		std::scoped_lock lk(_snapMutex);
		return _latestSnap;
	}

	bool ProbeBackend::ReadBoneFromSnapshot(std::uint32_t a_actorFormId, std::string_view a_boneName, BoneParamValues& a_out) const
	{
		if (a_actorFormId == 0 || a_boneName.empty()) return false;
		std::scoped_lock lk(_snapMutex);
		for (const auto& b : _latestSnap.bones) {
			if (b.actorFormId == a_actorFormId && b.name == a_boneName) {
				a_out.fieldMask = kBoneMaskGravity | kBoneMaskLinDamp | kBoneMaskAngDamp;
				a_out.gravityFactor = b.gravityFactor;
				a_out.linDamping = b.linDamping;
				a_out.angDamping = b.angDamping;
				return true;
			}
		}
		return false;
	}

	bool ProbeBackend::ReadConstraintFromSnapshot(
		std::uint32_t          a_actorFormId,
		std::string_view       a_boneA,
		std::string_view       a_boneB,
		ConstraintParamValues& a_out) const
	{
		if (a_actorFormId == 0 || a_boneA.empty() || a_boneB.empty()) return false;
		const auto       key = MakeUnorderedBonePairKey(a_boneA, a_boneB);
		std::scoped_lock lk(_snapMutex);
		for (const auto& c : _latestSnap.constraints) {
			if (c.actorFormId == a_actorFormId && MakeUnorderedBonePairKey(c.boneA, c.boneB) == key) {
				a_out.fieldMask = FDP_CST_ALL;
				a_out.linLo = c.linLo;
				a_out.linHi = c.linHi;
				a_out.linStiff = c.linStiff;
				a_out.linDamp = c.linDamp;
				a_out.linEq = c.linEq;
				a_out.angLo = c.angLo;
				a_out.angHi = c.angHi;
				a_out.angStiff = c.angStiff;
				a_out.angDamp = c.angDamp;
				a_out.angEq = c.angEq;
				return true;
			}
		}
		return false;
	}

	// --- Public C ABI v1.0 Implementation ---
	namespace
	{
		int32_t ApiGetStatus(FdpStatusV1* out)
		{
			if (!out) return FDP_ERR_INVALID_ARG;
			if (out->structSize != sizeof(FdpStatusV1)) return FDP_ERR_BAD_STRUCT_SIZE;
			const auto st = ProbeBackend::GetSingleton().GetStatus();
			std::memset(out, 0, sizeof(*out));
			out->structSize = sizeof(FdpStatusV1);
			out->apiVersion = FDP_API_VERSION_1;
			out->backendState = static_cast<uint32_t>(st.state);
			out->ready = (st.state == BackendState::kReady) ? 1u : 0u;
			out->globalEnabled = st.globalEnabled ? 1u : 0u;
			out->fsmpBase = static_cast<uint64_t>(st.module.baseAddress);
			for (int i = 0; i < 3; ++i) {
				out->ifaceVersion[i] = st.ifaceVerRaw[i];
				out->bulletVersion[i] = st.bulletVerRaw[i];
			}
			out->preStepCount = st.preStepCount;
			out->activeActors = st.writeStats.activeActors;
			out->activePresets = st.writeStats.activePresets;
			out->appliedBones = st.writeStats.appliedBones;
			out->appliedConstraints = st.writeStats.appliedConstraints;
			if (!st.offsetLabel.empty()) {
				std::strncpy(out->profileLabel, st.offsetLabel.c_str(), sizeof(out->profileLabel) - 1);
			}
			if (!st.module.sha256Lower.empty()) {
				std::strncpy(out->fsmpSha256, st.module.sha256Lower.c_str(), sizeof(out->fsmpSha256) - 1);
			}
			return FDP_OK;
		}

		void ApiSetGlobalEnabled(uint8_t enabled) { ProbeBackend::GetSingleton().SetGlobalEnabled(enabled != 0); }
		uint8_t ApiGetGlobalEnabled(void) { return ProbeBackend::GetSingleton().GetGlobalEnabled() ? 1u : 0u; }

		int32_t ApiSetBoneOverride(uint32_t actorFormId, const char* boneName, const FdpBoneParamsV1* params)
		{
			if (!boneName || !params) return FDP_ERR_INVALID_ARG;
			if (params->structSize != sizeof(FdpBoneParamsV1)) return FDP_ERR_BAD_STRUCT_SIZE;
			BoneParamValues v{};
			v.fieldMask = params->fieldMask & FDP_BONE_ALL;
			v.gravityFactor = params->gravityFactor;
			v.linDamping = params->linearDamping;
			v.angDamping = params->angularDamping;
			return ProbeBackend::GetSingleton().SetBoneOverride(actorFormId, boneName, v);
		}

		int32_t ApiClearBoneOverride(uint32_t actorFormId, const char* boneName)
		{
			if (!boneName) return FDP_ERR_INVALID_ARG;
			return ProbeBackend::GetSingleton().ClearBoneOverride(actorFormId, boneName);
		}

		int32_t ApiSetConstraintOverride(uint32_t actorFormId, const char* boneA, const char* boneB, const FdpConstraintParamsV1* params)
		{
			if (!boneA || !boneB || !params) return FDP_ERR_INVALID_ARG;
			if (params->structSize != sizeof(FdpConstraintParamsV1)) return FDP_ERR_BAD_STRUCT_SIZE;
			ConstraintParamValues v{};
			v.fieldMask = params->fieldMask & FDP_CST_ALL;
			for (int i = 0; i < 3; ++i) {
				v.linLo[i] = params->linLower[i];
				v.linHi[i] = params->linUpper[i];
				v.linStiff[i] = params->linStiffness[i];
				v.linDamp[i] = params->linDamping[i];
				v.linEq[i] = params->linEquilibrium[i];
				v.angLo[i] = params->angLower[i];
				v.angHi[i] = params->angUpper[i];
				v.angStiff[i] = params->angStiffness[i];
				v.angDamp[i] = params->angDamping[i];
				v.angEq[i] = params->angEquilibrium[i];
			}
			return ProbeBackend::GetSingleton().SetConstraintOverride(actorFormId, boneA, boneB, v);
		}

		int32_t ApiClearConstraintOverride(uint32_t actorFormId, const char* boneA, const char* boneB)
		{
			if (!boneA || !boneB) return FDP_ERR_INVALID_ARG;
			return ProbeBackend::GetSingleton().ClearConstraintOverride(actorFormId, boneA, boneB);
		}

		int32_t ApiCreatePresetFromXmlFiles(
			const char* const* xmlPaths,
			uint32_t           count,
			const float*       anchorPositions,
			uint32_t*          outHandle,
			FdpPresetInfoV1*   outInfo)
		{
			if (!xmlPaths || count < 2 || count > 128 || !outHandle) return FDP_ERR_INVALID_ARG;
			if (outInfo && outInfo->structSize != sizeof(FdpPresetInfoV1)) return FDP_ERR_BAD_STRUCT_SIZE;

			std::vector<std::string> paths;
			paths.reserve(count);
			for (uint32_t i = 0; i < count; ++i) {
				if (!xmlPaths[i] || xmlPaths[i][0] == '\0') return FDP_ERR_INVALID_ARG;
				paths.emplace_back(xmlPaths[i]);
			}
			std::vector<float> pos;
			if (anchorPositions) {
				pos.assign(anchorPositions, anchorPositions + count);
			}

			PresetSummary sum{};
			const auto    rc = ProbeBackend::GetSingleton().CreatePresetFromXmlFiles(paths, pos, *outHandle, outInfo ? &sum : nullptr);
			if (rc == FDP_OK && outInfo) {
				outInfo->anchorCount = sum.anchorCount;
				outInfo->diffBoneCount = sum.diffBoneCount;
				outInfo->diffConstraintCount = sum.diffConstraintCount;
				outInfo->refFrameMismatchCount = sum.refFrameMismatchCount;
				outInfo->reserved = 0;
			}
			return rc;
		}

		int32_t ApiDestroyPreset(uint32_t h) { return ProbeBackend::GetSingleton().DestroyPreset(h); }
		int32_t ApiSetActorPresetWeight(uint32_t fid, uint32_t h, float t) { return ProbeBackend::GetSingleton().SetActorPresetWeight(fid, h, t); }
		int32_t ApiClearActorPreset(uint32_t fid, uint32_t h) { return ProbeBackend::GetSingleton().ClearActorPreset(fid, h); }
		int32_t ApiClearActorAll(uint32_t fid, uint8_t restore) { return ProbeBackend::GetSingleton().ClearActorAll(fid, restore != 0); }
		void    ApiRestoreAllOriginals(void) { ProbeBackend::GetSingleton().RestoreAllOriginals(); }
		void    ApiRequestSnapshotCapture(uint8_t dump) { ProbeBackend::GetSingleton().RequestCapture(dump != 0); }

		int32_t ApiReadBoneSnapshot(uint32_t fid, const char* boneName, FdpBoneParamsV1* out)
		{
			if (!boneName || !out) return FDP_ERR_INVALID_ARG;
			if (out->structSize != sizeof(FdpBoneParamsV1)) return FDP_ERR_BAD_STRUCT_SIZE;
			BoneParamValues v{};
			if (!ProbeBackend::GetSingleton().ReadBoneFromSnapshot(fid, boneName, v)) return FDP_ERR_NOT_FOUND;
			out->fieldMask = v.fieldMask;
			out->gravityFactor = v.gravityFactor;
			out->linearDamping = v.linDamping;
			out->angularDamping = v.angDamping;
			return FDP_OK;
		}

		int32_t ApiReadConstraintSnapshot(uint32_t fid, const char* boneA, const char* boneB, FdpConstraintParamsV1* out)
		{
			if (!boneA || !boneB || !out) return FDP_ERR_INVALID_ARG;
			if (out->structSize != sizeof(FdpConstraintParamsV1)) return FDP_ERR_BAD_STRUCT_SIZE;
			ConstraintParamValues v{};
			if (!ProbeBackend::GetSingleton().ReadConstraintFromSnapshot(fid, boneA, boneB, v)) return FDP_ERR_NOT_FOUND;
			out->fieldMask = v.fieldMask;
			for (int i = 0; i < 3; ++i) {
				out->linLower[i] = v.linLo[i];
				out->linUpper[i] = v.linHi[i];
				out->linStiffness[i] = v.linStiff[i];
				out->linDamping[i] = v.linDamp[i];
				out->linEquilibrium[i] = v.linEq[i];
				out->angLower[i] = v.angLo[i];
				out->angUpper[i] = v.angHi[i];
				out->angStiffness[i] = v.angStiff[i];
				out->angDamping[i] = v.angDamp[i];
				out->angEquilibrium[i] = v.angEq[i];
			}
			return FDP_OK;
		}

		constexpr FdpApiV1 kApiV1{
			.structSize = sizeof(FdpApiV1),
			.apiVersion = FDP_API_VERSION_1,
			.GetStatus = ApiGetStatus,
			.SetGlobalEnabled = ApiSetGlobalEnabled,
			.GetGlobalEnabled = ApiGetGlobalEnabled,
			.SetBoneOverride = ApiSetBoneOverride,
			.ClearBoneOverride = ApiClearBoneOverride,
			.SetConstraintOverride = ApiSetConstraintOverride,
			.ClearConstraintOverride = ApiClearConstraintOverride,
			.CreatePresetFromXmlFiles = ApiCreatePresetFromXmlFiles,
			.DestroyPreset = ApiDestroyPreset,
			.SetActorPresetWeight = ApiSetActorPresetWeight,
			.ClearActorPreset = ApiClearActorPreset,
			.ClearActorAll = ApiClearActorAll,
			.RestoreAllOriginals = ApiRestoreAllOriginals,
			.RequestSnapshotCapture = ApiRequestSnapshotCapture,
			.ReadBoneSnapshot = ApiReadBoneSnapshot,
			.ReadConstraintSnapshot = ApiReadConstraintSnapshot
		};
	}

	const FdpApiV1* GetPublicApiV1() noexcept
	{
		return &kApiV1;
	}
}

extern "C" __declspec(dllexport) const FdpApiV1* FDP_GetApiV1(void)
{
	return FDP::GetPublicApiV1();
}
