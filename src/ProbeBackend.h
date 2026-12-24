#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "FsmpPluginApi.h"
#include "IFsmpDynamicParams.h"
#include "OffsetProfile.h"
#include "XmlAnchor.h"

namespace FDP
{
	enum class BackendState : std::uint8_t
	{
		kUninitialized = 0,
		kWaitingForFsmp,
		kFsmpNotLoaded,
		kUnsupportedHash,
		kVersionMismatch,
		kReady,
		kVerifyingFallback,
		kFallbackFailed
	};

	struct SkeletonSnap
	{
		std::uint64_t ptr{ 0 };
		std::string   nodeName;
		std::uint32_t actorFormId{ 0 };
		std::int32_t  boneCount{ 0 };
		std::int32_t  dynamicBoneCount{ 0 };
		bool          isPlayerMatched{ false };
		std::string   matchSource;
	};

	struct ConstraintSnap
	{
		std::uint64_t        ptr{ 0 };
		std::uint64_t        skeletonPtr{ 0 };
		std::uint32_t        actorFormId{ 0 };
		std::string          boneA;
		std::string          boneB;
		bool                 isPlayerMatched{ false };
		bool                 isAutoRename{ false };
		std::array<float, 3> linLo{};
		std::array<float, 3> linHi{};
		std::array<float, 3> linStiff{};
		std::array<float, 3> linDamp{};
		std::array<float, 3> linEq{};
		std::array<bool, 3>  linSpring{};
		std::array<float, 3> angLo{};
		std::array<float, 3> angHi{};
		std::array<float, 3> angStiff{};
		std::array<float, 3> angDamp{};
		std::array<float, 3> angEq{};
		std::array<bool, 3>  angSpring{};
	};

	struct BoneSnap
	{
		std::uint64_t ptr{ 0 };
		std::uint64_t skeletonPtr{ 0 };
		std::uint64_t nodePtr{ 0 };
		std::uint32_t actorFormId{ 0 };
		std::string   name;
		std::uint32_t colFlags{ 0 };
		std::int32_t  activationState{ 0 };
		float         gravityFactor{ 0.0f };
		float         linDamping{ 0.0f };
		float         angDamping{ 0.0f };
		std::int32_t  constraintCount{ 0 };
		bool          isDynamic{ false };
		bool          isPlayerMatched{ false };
		bool          isAutoRename{ false };
	};

	struct ProbeSnapshot
	{
		std::uint64_t               captureSeq{ 0 };
		std::uint64_t               preStepFrame{ 0 };
		float                       timeStep{ 0.0f };
		std::int32_t                totalCollisionObjects{ 0 };
		std::int32_t                rigidBodyCount{ 0 };
		std::int32_t                skyrimBoneCount{ 0 };
		std::int32_t                dynamicBoneCount{ 0 };
		std::int32_t                d6Spring2Count{ 0 };
		std::int32_t                uniqueSkeletonCount{ 0 };
		bool                        truncated{ false };
		std::vector<SkeletonSnap>   skeletons;
		std::vector<BoneSnap>       bones;
		std::vector<ConstraintSnap> constraints;
	};

	struct PingPongConfig
	{
		bool          enabled{ false };
		std::uint32_t actorFormId{ 0x14 };
		std::uint32_t presetHandle{ 0 };
		float         speed{ 0.35f };
		float         holdSec{ 0.4f };
	};

	struct ActorWriteState
	{
		std::map<std::uint32_t, float>                        presetWeights;  // handle -> t
		std::unordered_map<std::string, BoneParamValues>      bones;
		std::unordered_map<std::string, ConstraintParamValues> constraints;   // keyed by unordered pair
	};

	struct SharedWriteState
	{
		std::map<std::uint32_t, std::shared_ptr<const AnchorPreset>> presets;
		std::unordered_map<std::uint32_t, ActorWriteState>           actors;  // keyed by FormID
		PingPongConfig                                               pingPong{};
	};

	struct PresetSummary
	{
		std::uint32_t            handle{ 0 };
		std::uint32_t            anchorCount{ 0 };
		std::uint32_t            diffBoneCount{ 0 };
		std::uint32_t            diffConstraintCount{ 0 };
		std::uint32_t            refFrameMismatchCount{ 0 };
		std::vector<std::string> sourcePaths;
		std::vector<std::string> warnings;
	};

	struct WriteStats
	{
		float         pingPongT{ 0.0f };
		std::uint32_t activeActors{ 0 };
		std::uint32_t activePresets{ 0 };
		std::int32_t  appliedBones{ 0 };
		std::int32_t  appliedConstraints{ 0 };
		std::uint64_t lastWriteFrame{ 0 };
		std::uint32_t savedOriginalsBones{ 0 };
		std::uint32_t savedOriginalsConstraints{ 0 };
	};

	struct BackendStatus
	{
		BackendState   state{ BackendState::kUninitialized };
		std::string    reason;
		bool           globalEnabled{ true };
		ModuleIdentity module;
		bool           hasInterface{ false };
		std::int32_t   ifaceVerRaw[3]{};
		std::int32_t   bulletVerRaw[3]{};
		std::string    ifaceVersion;
		std::string    bulletVersion;
		bool           hasOffsets{ false };
		bool           isFallbackProfile{ false };
		bool           fallbackEnabled{ true };
		std::string    offsetLabel;
		std::string    offsetSource;
		std::string    rttiSummary;
		std::uint64_t  preStepCount{ 0 };
		std::uint64_t  lastCaptureSeq{ 0 };
		bool           capturePending{ false };
		bool           listenerRegistered{ false };
		std::uint64_t  playerRoot3p{ 0 };
		std::uint64_t  playerRoot1p{ 0 };
		WriteStats     writeStats{};
	};

	class ProbeBackend final : public RE::BSTEventSink<hdt::PreStepEvent>
	{
	public:
		static ProbeBackend& GetSingleton();

		void OnPluginLoad();
		void OnPostLoad();
		void OnFsmpInterfaceMessage(void* a_data);
		void OnDataLoaded();
		void OnPreLoadGame();
		void OnPostLoadGame();

		// Must be called on the main/render thread (e.g. from Menu or lifecycle hook).
		void RefreshPlayerRootsFromMainThread();

		// Thread-safe runtime controls (used by both C ABI and SMF Menu).
		void SetGlobalEnabled(bool a_enabled);
		bool GetGlobalEnabled() const;

		std::int32_t SetBoneOverride(std::uint32_t a_actorFormId, std::string_view a_boneName, const BoneParamValues& a_params);
		std::int32_t ClearBoneOverride(std::uint32_t a_actorFormId, std::string_view a_boneName);

		std::int32_t SetConstraintOverride(
			std::uint32_t                a_actorFormId,
			std::string_view             a_boneA,
			std::string_view             a_boneB,
			const ConstraintParamValues& a_params);
		std::int32_t ClearConstraintOverride(std::uint32_t a_actorFormId, std::string_view a_boneA, std::string_view a_boneB);

		std::int32_t CreatePresetFromXmlFiles(
			const std::vector<std::string>& a_paths,
			const std::vector<float>&       a_positions,
			std::uint32_t&                  a_outHandle,
			PresetSummary*                  a_outSummary = nullptr,
			std::string*                    a_outErr = nullptr);
		std::int32_t               DestroyPreset(std::uint32_t a_presetHandle);
		std::vector<PresetSummary> ListPresets() const;

		std::int32_t SetActorPresetWeight(std::uint32_t a_actorFormId, std::uint32_t a_presetHandle, float a_t);
		std::int32_t ClearActorPreset(std::uint32_t a_actorFormId, std::uint32_t a_presetHandle);

		std::int32_t ClearActorAll(std::uint32_t a_actorFormId, bool a_restoreOriginals);
		void         RestoreAllOriginals();

		void           SetPingPongConfig(const PingPongConfig& a_cfg);
		PingPongConfig GetPingPongConfig() const;

		void          RequestCapture(bool a_dumpToLog = false);
		std::uint64_t GetLastCaptureSeq() const noexcept { return _captureSeq.load(std::memory_order_acquire); }
		BackendStatus GetStatus() const;
		ProbeSnapshot GetLatestSnapshot() const;

		bool ReadBoneFromSnapshot(std::uint32_t a_actorFormId, std::string_view a_boneName, BoneParamValues& a_out) const;
		bool ReadConstraintFromSnapshot(
			std::uint32_t          a_actorFormId,
			std::string_view       a_boneA,
			std::string_view       a_boneB,
			ConstraintParamValues& a_out) const;

		// RE::BSTEventSink<hdt::PreStepEvent> (called on FSMP TBB worker thread!)
		RE::BSEventNotifyControl ProcessEvent(
			const hdt::PreStepEvent*               a_event,
			RE::BSTEventSource<hdt::PreStepEvent>* a_source) override;

	private:
		struct SavedBoneOrig
		{
			float gravityFactor{ 0.0f };
			float linDamping{ 0.0f };
			float angDamping{ 0.0f };
		};

		struct SavedCstOrig
		{
			std::array<float, 3> linLo{};
			std::array<float, 3> linHi{};
			std::array<float, 3> linStiff{};
			std::array<float, 3> linDamp{};
			std::array<float, 3> linEq{};
			std::array<float, 3> angLo{};
			std::array<float, 3> angHi{};
			std::array<float, 3> angStiff{};
			std::array<float, 3> angDamp{};
			std::array<float, 3> angEq{};
		};

		ProbeBackend() = default;
		void LogModuleIdentityLocked(const char* a_prefix) const;
		void ResolveSha256ProfileLocked();
		void TryAttachLocked();
		void FailFallback(const std::string& a_reason);
		void RunFallbackSelfCheckOnWorker(const hdt::PreStepEvent& a_event, std::uint64_t a_frame);
		bool IsExpectedD6s2Vft(std::uintptr_t a_vft) const noexcept;
		void DumpSnapshotToLog(const ProbeSnapshot& a_snap) const;
		void PruneEmptyActorLocked(std::uint32_t a_actorFormId);
		void ApplyWritesOnWorker(
			const hdt::PreStepEvent&                  a_event,
			std::uint64_t                             a_frame,
			std::uint32_t                             a_playerFormId,
			const std::array<std::uint64_t, 6>&       a_playerNodes,
			bool                                      a_globalEnabled,
			bool                                      a_restoreAll,
			const std::unordered_set<std::uint32_t>&  a_restoreActors);

		mutable std::mutex                _mutex;
		RuntimeConfig                     _config{};
		BackendState                      _state{ BackendState::kUninitialized };
		std::string                       _reason{ "Not initialized" };
		ModuleIdentity                    _module{};
		RttiProbeResult                   _rtti{};
		hdt::PluginInterface*             _iface{ nullptr };
		hdt::PluginInterface::VersionInfo _verInfo{};
		bool                              _hasOffsets{ false };
		bool                              _isFallbackMode{ false };
		FsmpOffsets                       _offsets{};
		bool                              _listenerAttached{ false };
		bool                              _msgListenerOk{ false };
		bool                              _diagLogged{ false };
		std::uintptr_t                    _expectedRbVft{ 0 };
		std::uintptr_t                    _expectedBoneVft{ 0 };
		std::vector<std::uintptr_t>       _expectedD6s2Vfts;
		std::int32_t                      _fbMinBones{ 6 };
		std::int32_t                      _fbMinCsts{ 2 };

		// 0 = none (sha256 or inactive), 1 = pending read-only self-check, 2 = passed, 3 = failed
		std::atomic<std::uint8_t>                 _fallbackPhase{ 0 };
		std::atomic<bool>                         _ready{ false };
		std::atomic<bool>                         _globalEnabled{ true };
		std::atomic<bool>                         _inLoadTransition{ false };
		std::atomic<bool>                         _captureRequested{ false };
		std::atomic<bool>                         _dumpRequested{ false };
		std::atomic<bool>                         _autoCapturePending{ false };
		std::atomic<std::uint64_t>                _autoCaptureTargetStep{ 0 };
		std::atomic<std::uint64_t>                _preStepCount{ 0 };
		std::atomic<std::uint64_t>                _captureSeq{ 0 };
		std::atomic<std::uint64_t>                _playerRoot3p{ 0 };
		std::atomic<std::uint64_t>                _playerRoot1p{ 0 };
		std::atomic<std::uint32_t>                _playerFormId{ 0x14 };
		std::array<std::atomic<std::uint64_t>, 6> _playerNodeCandidates{};

		mutable std::mutex _snapMutex;
		ProbeSnapshot      _latestSnap{};

		// Write state sync (any thread -> worker thread via generation counter)
		mutable std::mutex                _writeMutex;
		SharedWriteState                  _writeState{};
		std::uint32_t                     _nextPresetHandle{ 1 };
		std::unordered_set<std::uint32_t> _pendingRestoreActors;
		std::atomic<std::uint64_t>        _writeGen{ 0 };
		std::atomic<bool>                 _hasPendingRestore{ false };
		std::atomic<bool>                 _restoreAllRequested{ false };
		std::atomic<bool>                 _clearOriginalsRequested{ false };

		// Worker-thread-only state (touched exclusively inside PreStepEvent)
		std::uint64_t    _fbNonEmptyFrames{ 0 };
		std::uint64_t    _fbSeenRigidBodies{ 0 };
		bool             _fbWarnedWait{ false };
		std::uint64_t    _workerWriteGen{ 0 };
		SharedWriteState _workerState{};
		float            _ppT{ 0.0f };
		float            _ppDir{ 1.0f };
		float            _ppHoldTimer{ 0.0f };
		std::uint32_t    _ppLastPreset{ 0 };
		std::uint32_t    _ppLastActor{ 0 };
		std::unordered_map<std::uint32_t, std::unordered_map<std::string, SavedBoneOrig>> _origBones;
		std::unordered_map<std::uint32_t, std::unordered_map<std::string, SavedCstOrig>>  _origCsts;

		// Worker -> UI/API stats
		std::atomic<float>         _statPingPongT{ 0.0f };
		std::atomic<std::uint32_t> _statActiveActors{ 0 };
		std::atomic<std::uint32_t> _statActivePresets{ 0 };
		std::atomic<std::int32_t>  _statAppliedBones{ 0 };
		std::atomic<std::int32_t>  _statAppliedCsts{ 0 };
		std::atomic<std::uint64_t> _statLastWriteFrame{ 0 };
		std::atomic<std::uint32_t> _statOrigBones{ 0 };
		std::atomic<std::uint32_t> _statOrigCsts{ 0 };
	};

	const char*     BackendStateToString(BackendState a_state);
	const FdpApiV1* GetPublicApiV1() noexcept;
}
