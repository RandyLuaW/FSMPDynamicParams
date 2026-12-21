#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace FDP
{
	inline constexpr std::uint32_t kBoneMaskGravity = 1u << 0;
	inline constexpr std::uint32_t kBoneMaskLinDamp = 1u << 1;
	inline constexpr std::uint32_t kBoneMaskAngDamp = 1u << 2;

	inline constexpr std::uint32_t kCstMaskLinLo    = 1u << 0;
	inline constexpr std::uint32_t kCstMaskLinHi    = 1u << 1;
	inline constexpr std::uint32_t kCstMaskLinStiff = 1u << 2;
	inline constexpr std::uint32_t kCstMaskLinDamp  = 1u << 3;
	inline constexpr std::uint32_t kCstMaskLinEq    = 1u << 4;
	inline constexpr std::uint32_t kCstMaskAngLo    = 1u << 5;
	inline constexpr std::uint32_t kCstMaskAngHi    = 1u << 6;
	inline constexpr std::uint32_t kCstMaskAngStiff = 1u << 7;
	inline constexpr std::uint32_t kCstMaskAngDamp  = 1u << 8;
	inline constexpr std::uint32_t kCstMaskAngEq    = 1u << 9;

	struct BoneParamValues
	{
		std::uint32_t fieldMask{ 0 };
		float         gravityFactor{ 1.0f };
		float         linDamping{ 0.0f };
		float         angDamping{ 0.0f };
	};

	struct ConstraintParamValues
	{
		std::uint32_t        fieldMask{ 0 };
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

	struct XmlBoneEntry
	{
		std::string     name;
		bool            isDynamic{ false };
		float           mass{ 0.0f };
		BoneParamValues params{};
	};

	struct XmlConstraintEntry
	{
		std::string           boneA;
		std::string           boneB;
		bool                  hasRefFrameA{ false };
		bool                  useLinearReferenceFrameA{ false };
		ConstraintParamValues params{};
	};

	struct XmlSystemData
	{
		std::unordered_map<std::string, XmlBoneEntry>       bones;
		std::unordered_map<std::string, XmlConstraintEntry> constraints;  // keyed by unordered pair
	};

	struct BoneTrack
	{
		std::string                  boneName;
		std::uint32_t                diffMask{ 0 };
		std::vector<BoneParamValues> values;  // one per anchor
	};

	struct ConstraintTrack
	{
		std::string                        pairKey;
		std::string                        boneA;
		std::string                        boneB;
		std::uint32_t                      diffMask{ 0 };
		bool                               refFrameMismatch{ false };
		std::vector<ConstraintParamValues> values;  // one per anchor
	};

	struct AnchorPreset
	{
		std::vector<float>           positions;  // ascending
		std::vector<std::string>     sourcePaths;
		std::vector<BoneTrack>       boneTracks;
		std::vector<ConstraintTrack> constraintTracks;
		std::uint32_t                refFrameMismatchCount{ 0 };
		std::vector<std::string>     warnings;

		// Fast lookup maps pointing into boneTracks / constraintTracks indices.
		std::unordered_map<std::string, std::size_t> boneIndex;
		std::unordered_map<std::string, std::size_t> constraintIndex;

		bool EvaluateBone(std::string_view a_boneName, float a_t, BoneParamValues& a_out) const noexcept;
		bool EvaluateConstraint(std::string_view a_pairKey, float a_t, ConstraintParamValues& a_out) const noexcept;
	};

	std::string MakeUnorderedBonePairKey(std::string_view a_boneA, std::string_view a_boneB);

	bool ParseSmpXmlText(std::string_view a_xml, XmlSystemData& a_out, std::string* a_err = nullptr);
	bool ParseSmpXmlFile(const std::string& a_path, XmlSystemData& a_out, std::string* a_err = nullptr);

	bool BuildAnchorPresetFromFiles(
		const std::vector<std::string>& a_paths,
		const std::vector<float>&       a_positions,  // empty -> uniform [0, 1]
		AnchorPreset&                   a_out,
		std::string*                    a_err = nullptr);

	bool BuildAnchorPresetFromSystems(
		const std::vector<std::string>&   a_labels,
		const std::vector<XmlSystemData>& a_systems,
		const std::vector<float>&         a_positions,
		AnchorPreset&                     a_out,
		std::string*                      a_err = nullptr);
}
