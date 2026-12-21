#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace FDP
{
	struct FsmpOffsets
	{
		std::string label;
		std::string fsmpVersion;
		std::string variant;
		std::string sha256;
		std::string source;  // "external-json" or "builtin"

		// Expected PluginInterface::VersionInfo
		std::int32_t expectedIfaceMajor{ 2 };
		std::int32_t expectedBulletMajor{ 3 };
		std::int32_t expectedBulletMinor{ 24 };

		// Vtable RVAs inside hdtsmp64.dll (0 = skip check)
		std::uint32_t rvaSkyrimBoneVftable{ 0 };
		std::uint32_t rvaRigidBodyVftable{ 0 };

		// btCollisionObject
		std::uint32_t offColFlags{ 0xE8 };
		std::uint32_t offColActivationState{ 0xF8 };
		std::uint32_t offColInternalType{ 0x118 };
		std::uint32_t offColUserObjectPtr{ 0x120 };

		// btRigidBody
		std::uint32_t offRbLinearDamping{ 0x240 };
		std::uint32_t offRbAngularDamping{ 0x244 };
		std::uint32_t offRbConstraintRefsSize{ 0x274 };
		std::uint32_t offRbConstraintRefsData{ 0x280 };

		// hdt::SkinnedMeshBone / hdt::SkyrimBone
		std::uint32_t offBoneName{ 0x18 };
		std::uint32_t offBoneGravityFactor{ 0x28 };
		std::uint32_t offBoneRigidBody{ 0x30 };
		std::uint32_t offSkyrimBoneNode{ 0x418 };
		std::uint32_t offSkyrimBoneSkeleton{ 0x420 };

		// btTypedConstraint
		std::uint32_t offCstObjectType{ 0x08 };
		std::uint32_t offCstRbA{ 0x28 };
		std::uint32_t offCstRbB{ 0x30 };
		std::int32_t  cstTypeD6Spring2{ 12 };

		// btGeneric6DofSpring2Constraint
		std::uint32_t offLinLowerLimit{ 0x310 };
		std::uint32_t offLinUpperLimit{ 0x320 };
		std::uint32_t offLinEnableSpring{ 0x386 };
		std::uint32_t offLinStiffness{ 0x3A0 };
		std::uint32_t offLinDamping{ 0x3C0 };
		std::uint32_t offLinEquilibrium{ 0x3E0 };

		std::uint32_t offAngLimitsBase{ 0x470 };
		std::uint32_t offAngLimitsStride{ 0x60 };
		std::uint32_t offAngLoLimit{ 0x00 };
		std::uint32_t offAngHiLimit{ 0x04 };
		std::uint32_t offAngEnableSpring{ 0x30 };
		std::uint32_t offAngStiffness{ 0x34 };
		std::uint32_t offAngDamping{ 0x3C };
		std::uint32_t offAngEquilibrium{ 0x44 };
	};

	struct RuntimeConfig
	{
		bool         allowVerifiedFallback{ true };
		std::int32_t minFallbackBones{ 6 };
		std::int32_t minFallbackConstraints{ 2 };
		bool         loadedFromFile{ false };
	};

	struct ModuleIdentity
	{
		bool           loaded{ false };
		std::uintptr_t baseAddress{ 0 };
		std::uint32_t  sizeOfImage{ 0 };
		std::uint64_t  fileSize{ 0 };
		std::string    moduleNameUtf8;
		std::string    filePathUtf8;
		std::string    sha256Lower;
		std::string    fileVersion;
		std::string    sksePluginName;
		std::string    sksePluginVersion;
		std::string    pdbName;
		std::string    pdbGuidAge;
		bool           resolvedFromInterface{ false };
	};

	struct RttiProbeResult
	{
		bool                       scanned{ false };
		bool                       hasSkyrimBoneTd{ false };
		bool                       hasRigidBodyTd{ false };
		bool                       hasD6Spring2Td{ false };
		bool                       hasPluginIfaceTd{ false };
		std::uint32_t              skyrimBoneMatchCount{ 0 };
		std::uint32_t              rigidBodyMatchCount{ 0 };
		std::uint32_t              rvaSkyrimBoneVftable{ 0 };
		std::uint32_t              rvaRigidBodyVftable{ 0 };
		std::vector<std::uint32_t> rvaD6Spring2Vftables;
	};

	RuntimeConfig              LoadRuntimeConfig(const char* a_iniPath);
	ModuleIdentity             InspectFsmpModule(std::uintptr_t a_hintAddress = 0);
	std::optional<FsmpOffsets> ResolveOffsetsForSha256(const std::string& a_sha256Lower, const char* a_offsetsDir);
	RttiProbeResult            ScanFsmpRttiVftables(std::uintptr_t a_baseAddress, std::uint32_t a_sizeOfImage);
	FsmpOffsets                MakeFsmp411FallbackTemplate(const RttiProbeResult& a_rtti, std::int32_t a_ifaceMajor, std::int32_t a_bulletMajor, std::int32_t a_bulletMinor);
	std::string                FormatRttiSummary(const RttiProbeResult& a_rtti);

	// SEH-guarded POD-only memory readers (used during one-time RTTI scan & fallback self-check).
	bool SafeReadMemory(std::uintptr_t a_addr, void* a_dst, std::size_t a_len) noexcept;
	bool SafeReadAsciiString(std::uintptr_t a_addr, char* a_dst, std::size_t a_cap, std::size_t& a_outLen) noexcept;
}
