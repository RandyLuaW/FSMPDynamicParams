#include "XmlAnchor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <numeric>

namespace FDP
{
	namespace
	{
		constexpr float kDiffEps = 1e-5f;

		inline bool IsSpace(char c) noexcept
		{
			return c == ' ' || c == '\t' || c == '\r' || c == '\n';
		}

		inline bool IsNameChar(char c) noexcept
		{
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			       (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ':' || c == '.';
		}

		std::string Trim(std::string_view s)
		{
			std::size_t b = 0;
			while (b < s.size() && IsSpace(s[b])) ++b;
			std::size_t e = s.size();
			while (e > b && IsSpace(s[e - 1])) --e;
			return std::string(s.substr(b, e - b));
		}

		bool ParseFloat(std::string_view s, float& out) noexcept
		{
			std::string t = Trim(s);
			if (t.empty()) return false;
			char*       end = nullptr;
			const float v = std::strtof(t.c_str(), &end);
			if (end == t.c_str() || !std::isfinite(v)) return false;
			out = v;
			return true;
		}

		bool ParseBool(std::string_view s, bool& out) noexcept
		{
			std::string t = Trim(s);
			for (char& c : t) {
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			}
			if (t == "true" || t == "1") { out = true; return true; }
			if (t == "false" || t == "0") { out = false; return true; }
			return false;
		}

		struct XmlAttr
		{
			std::string_view key;
			std::string_view val;
		};

		std::string_view FindAttr(const std::vector<XmlAttr>& attrs, std::string_view key) noexcept
		{
			for (const auto& a : attrs) {
				if (a.key == key) return a.val;
			}
			return {};
		}

		bool ParseVec3Attrs(const std::vector<XmlAttr>& attrs, std::array<float, 3>& out) noexcept
		{
			float x = 0.0f, y = 0.0f, z = 0.0f;
			const auto sx = FindAttr(attrs, "x");
			const auto sy = FindAttr(attrs, "y");
			const auto sz = FindAttr(attrs, "z");
			if (!ParseFloat(sx, x) || !ParseFloat(sy, y) || !ParseFloat(sz, z)) {
				return false;
			}
			out = { x, y, z };
			return true;
		}

		inline bool Vec3Differs(const std::array<float, 3>& a, const std::array<float, 3>& b) noexcept
		{
			return std::fabs(a[0] - b[0]) > kDiffEps ||
			       std::fabs(a[1] - b[1]) > kDiffEps ||
			       std::fabs(a[2] - b[2]) > kDiffEps;
		}

		inline float Lerp(float a, float b, float u) noexcept
		{
			return a + (b - a) * u;
		}

		inline float LogLerp(float a, float b, float u) noexcept
		{
			if (a <= 0.001f || b <= 0.001f) {
				return Lerp(a, b, u);
			}
			return std::exp(Lerp(std::log(a), std::log(b), u));
		}

		inline std::array<float, 3> Lerp3(const std::array<float, 3>& a, const std::array<float, 3>& b, float u) noexcept
		{
			return { Lerp(a[0], b[0], u), Lerp(a[1], b[1], u), Lerp(a[2], b[2], u) };
		}

		inline std::array<float, 3> LogLerp3(const std::array<float, 3>& a, const std::array<float, 3>& b, float u) noexcept
		{
			return { LogLerp(a[0], b[0], u), LogLerp(a[1], b[1], u), LogLerp(a[2], b[2], u) };
		}

		void FindSegment(const std::vector<float>& pos, float t, std::size_t& i0, std::size_t& i1, float& u) noexcept
		{
			const auto n = pos.size();
			if (n == 0) { i0 = i1 = 0; u = 0.0f; return; }
			if (n == 1 || t <= pos.front()) { i0 = i1 = 0; u = 0.0f; return; }
			if (t >= pos.back()) { i0 = i1 = n - 1; u = 0.0f; return; }
			for (std::size_t i = 0; i + 1 < n; ++i) {
				if (t <= pos[i + 1]) {
					i0 = i;
					i1 = i + 1;
					const float span = pos[i1] - pos[i0];
					u = (span > 1e-6f) ? ((t - pos[i0]) / span) : 0.0f;
					return;
				}
			}
			i0 = i1 = n - 1;
			u = 0.0f;
		}

		struct BoneTemplate
		{
			bool            hasMass{ false };
			float           mass{ 0.0f };
			BoneParamValues params{};
		};

		struct ConstraintTemplate
		{
			bool                  hasRefFrameA{ false };
			bool                  useLinearReferenceFrameA{ false };
			ConstraintParamValues params{};
		};

		enum class Scope
		{
			kRoot,
			kBoneDefault,
			kBone,
			kCstDefault,
			kCst
		};

		void ApplyBoneScalar(BoneTemplate& dst, std::string_view tag, std::string_view text)
		{
			float v = 0.0f;
			if (!ParseFloat(text, v)) return;
			if (tag == "mass") {
				dst.hasMass = true;
				dst.mass = v;
			} else if (tag == "gravity-factor") {
				dst.params.fieldMask |= kBoneMaskGravity;
				dst.params.gravityFactor = v;
			} else if (tag == "linearDamping") {
				dst.params.fieldMask |= kBoneMaskLinDamp;
				dst.params.linDamping = v;
			} else if (tag == "angularDamping") {
				dst.params.fieldMask |= kBoneMaskAngDamp;
				dst.params.angDamping = v;
			}
		}

		void ApplyCstTag(ConstraintTemplate& dst, std::string_view tag, const std::vector<XmlAttr>& attrs)
		{
			std::array<float, 3> v{};
			if (tag == "linearLowerLimit" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskLinLo; dst.params.linLo = v; }
			else if (tag == "linearUpperLimit" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskLinHi; dst.params.linHi = v; }
			else if (tag == "linearStiffness" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskLinStiff; dst.params.linStiff = v; }
			else if (tag == "linearDamping" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskLinDamp; dst.params.linDamp = v; }
			else if (tag == "linearEquilibrium" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskLinEq; dst.params.linEq = v; }
			else if (tag == "angularLowerLimit" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskAngLo; dst.params.angLo = v; }
			else if (tag == "angularUpperLimit" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskAngHi; dst.params.angHi = v; }
			else if (tag == "angularStiffness" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskAngStiff; dst.params.angStiff = v; }
			else if (tag == "angularDamping" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskAngDamp; dst.params.angDamp = v; }
			else if (tag == "angularEquilibrium" && ParseVec3Attrs(attrs, v)) { dst.params.fieldMask |= kCstMaskAngEq; dst.params.angEq = v; }
		}

		// Minimal tolerant XML tokenizer supporting missing whitespace between attributes and UTF-8 BOM.
		std::string StripComments(std::string_view raw)
		{
			if (raw.size() >= 3 &&
				static_cast<unsigned char>(raw[0]) == 0xEF &&
				static_cast<unsigned char>(raw[1]) == 0xBB &&
				static_cast<unsigned char>(raw[2]) == 0xBF) {
				raw.remove_prefix(3);
			}
			std::string out;
			out.reserve(raw.size());
			std::size_t i = 0;
			while (i < raw.size()) {
				if (i + 4 <= raw.size() && raw.substr(i, 4) == "<!--") {
					auto end = raw.find("-->", i + 4);
					if (end == std::string_view::npos) break;
					i = end + 3;
					continue;
				}
				out.push_back(raw[i++]);
			}
			return out;
		}
	}

	std::string MakeUnorderedBonePairKey(std::string_view a_boneA, std::string_view a_boneB)
	{
		std::string key;
		key.reserve(a_boneA.size() + a_boneB.size() + 1);
		if (a_boneA <= a_boneB) {
			key.append(a_boneA);
			key.push_back('|');
			key.append(a_boneB);
		} else {
			key.append(a_boneB);
			key.push_back('|');
			key.append(a_boneA);
		}
		return key;
	}

	bool AnchorPreset::EvaluateBone(std::string_view a_boneName, float a_t, BoneParamValues& a_out) const noexcept
	{
		auto it = boneIndex.find(std::string(a_boneName));
		if (it == boneIndex.end()) return false;
		const auto& tr = boneTracks[it->second];
		if (tr.values.empty() || tr.diffMask == 0) return false;

		std::size_t i0 = 0, i1 = 0;
		float       u = 0.0f;
		FindSegment(positions, a_t, i0, i1, u);
		const auto& v0 = tr.values[i0];
		const auto& v1 = tr.values[i1];

		a_out.fieldMask = tr.diffMask;
		a_out.gravityFactor = Lerp(v0.gravityFactor, v1.gravityFactor, u);
		a_out.linDamping = Lerp(v0.linDamping, v1.linDamping, u);
		a_out.angDamping = Lerp(v0.angDamping, v1.angDamping, u);
		return true;
	}

	bool AnchorPreset::EvaluateConstraint(std::string_view a_pairKey, float a_t, ConstraintParamValues& a_out) const noexcept
	{
		auto it = constraintIndex.find(std::string(a_pairKey));
		if (it == constraintIndex.end()) return false;
		const auto& tr = constraintTracks[it->second];
		if (tr.values.empty() || tr.diffMask == 0) return false;

		std::size_t i0 = 0, i1 = 0;
		float       u = 0.0f;
		FindSegment(positions, a_t, i0, i1, u);
		const auto& v0 = tr.values[i0];
		const auto& v1 = tr.values[i1];

		a_out.fieldMask = tr.diffMask;
		a_out.linLo = Lerp3(v0.linLo, v1.linLo, u);
		a_out.linHi = Lerp3(v0.linHi, v1.linHi, u);
		a_out.linStiff = LogLerp3(v0.linStiff, v1.linStiff, u);
		a_out.linDamp = Lerp3(v0.linDamp, v1.linDamp, u);
		a_out.linEq = Lerp3(v0.linEq, v1.linEq, u);
		a_out.angLo = Lerp3(v0.angLo, v1.angLo, u);
		a_out.angHi = Lerp3(v0.angHi, v1.angHi, u);
		a_out.angStiff = LogLerp3(v0.angStiff, v1.angStiff, u);
		a_out.angDamp = Lerp3(v0.angDamp, v1.angDamp, u);
		a_out.angEq = Lerp3(v0.angEq, v1.angEq, u);
		return true;
	}

	bool ParseSmpXmlText(std::string_view a_xml, XmlSystemData& a_out, std::string* a_err)
	{
		a_out = {};
		const std::string clean = StripComments(a_xml);
		std::string_view  s(clean);

		BoneTemplate                                      currentBoneDefault{};
		std::unordered_map<std::string, BoneTemplate>     namedBoneTemplates;
		ConstraintTemplate                                currentCstDefault{};
		std::unordered_map<std::string, ConstraintTemplate> namedCstTemplates;

		Scope              scope = Scope::kRoot;
		int                nestedDepth = 0;
		BoneTemplate       activeBone{};
		std::string        activeBoneName;
		ConstraintTemplate activeCst{};
		std::string        activeCstTplName;
		std::string        activeCstA;
		std::string        activeCstB;
		std::string_view   openLeafTag{};
		std::size_t        leafTextStart = 0;

		std::vector<XmlAttr> attrs;
		attrs.reserve(8);

		auto commitBone = [&]() {
			if (activeBoneName.empty()) return;
			XmlBoneEntry e{};
			e.name = activeBoneName;
			e.mass = activeBone.mass;
			e.isDynamic = activeBone.hasMass && activeBone.mass > 0.0f;
			e.params = activeBone.params;
			if (e.isDynamic) {
				// Dynamic bones in FSMP have default gravity-factor=1, linear/angular damping=0.
				if ((e.params.fieldMask & kBoneMaskGravity) == 0) {
					e.params.fieldMask |= kBoneMaskGravity;
					e.params.gravityFactor = 1.0f;
				}
				if ((e.params.fieldMask & kBoneMaskLinDamp) == 0) {
					e.params.fieldMask |= kBoneMaskLinDamp;
					e.params.linDamping = 0.0f;
				}
				if ((e.params.fieldMask & kBoneMaskAngDamp) == 0) {
					e.params.fieldMask |= kBoneMaskAngDamp;
					e.params.angDamping = 0.0f;
				}
			}
			a_out.bones[e.name] = std::move(e);
		};

		auto commitCst = [&]() {
			if (activeCstA.empty() || activeCstB.empty()) return;
			XmlConstraintEntry e{};
			e.boneA = activeCstA;
			e.boneB = activeCstB;
			e.hasRefFrameA = activeCst.hasRefFrameA;
			e.useLinearReferenceFrameA = activeCst.useLinearReferenceFrameA;
			e.params = activeCst.params;
			a_out.constraints[MakeUnorderedBonePairKey(e.boneA, e.boneB)] = std::move(e);
		};

		bool sawSystem = false;
		std::size_t i = 0;
		while (i < s.size()) {
			auto lt = s.find('<', i);
			if (lt == std::string_view::npos) break;

			if (!openLeafTag.empty()) {
				std::string_view text = s.substr(leafTextStart, lt - leafTextStart);
				if (scope == Scope::kBoneDefault || scope == Scope::kBone) {
					ApplyBoneScalar(activeBone, openLeafTag, text);
				} else if ((scope == Scope::kCstDefault || scope == Scope::kCst) && openLeafTag == "useLinearReferenceFrameA") {
					bool bv = false;
					if (ParseBool(text, bv)) {
						activeCst.hasRefFrameA = true;
						activeCst.useLinearReferenceFrameA = bv;
					}
				}
				openLeafTag = {};
			}

			if (lt + 1 >= s.size()) break;
			char next = s[lt + 1];
			if (next == '?' || next == '!') {
				auto gt = s.find('>', lt + 2);
				if (gt == std::string_view::npos) break;
				i = gt + 1;
				continue;
			}

			bool isClose = (next == '/');
			std::size_t p = lt + (isClose ? 2 : 1);
			while (p < s.size() && IsSpace(s[p])) ++p;
			std::size_t nameStart = p;
			while (p < s.size() && IsNameChar(s[p])) ++p;
			std::string_view tag = s.substr(nameStart, p - nameStart);

			attrs.clear();
			bool selfClose = false;
			if (!isClose) {
				while (p < s.size()) {
					while (p < s.size() && IsSpace(s[p])) ++p;
					if (p >= s.size()) break;
					if (s[p] == '>') { ++p; break; }
					if (s[p] == '/' && p + 1 < s.size() && s[p + 1] == '>') { selfClose = true; p += 2; break; }
					std::size_t ks = p;
					while (p < s.size() && IsNameChar(s[p])) ++p;
					std::string_view key = s.substr(ks, p - ks);
					while (p < s.size() && IsSpace(s[p])) ++p;
					if (p < s.size() && s[p] == '=') {
						++p;
						while (p < s.size() && IsSpace(s[p])) ++p;
						if (p < s.size() && (s[p] == '"' || s[p] == '\'')) {
							char q = s[p++];
							std::size_t vs = p;
							while (p < s.size() && s[p] != q) ++p;
							std::string_view val = s.substr(vs, p - vs);
							if (p < s.size() && s[p] == q) ++p;
							if (!key.empty()) attrs.push_back({ key, val });
						} else {
							std::size_t vs = p;
							while (p < s.size() && !IsSpace(s[p]) && s[p] != '>' && s[p] != '/') ++p;
							if (!key.empty()) attrs.push_back({ key, s.substr(vs, p - vs) });
						}
					} else {
						// Skip unexpected token to avoid infinite loop.
						if (key.empty()) ++p;
					}
				}
			} else {
				auto gt = s.find('>', p);
				if (gt == std::string_view::npos) break;
				p = gt + 1;
			}
			i = p;

			if (tag == "system") {
				sawSystem = true;
				continue;
			}

			if (!isClose) {
				if (scope == Scope::kRoot) {
					if (tag == "bone-default") {
						activeBone = BoneTemplate{};
						auto ext = FindAttr(attrs, "extends");
						if (!ext.empty()) {
							if (auto it = namedBoneTemplates.find(std::string(ext)); it != namedBoneTemplates.end()) {
								activeBone = it->second;
							}
						}
						activeBoneName = std::string(FindAttr(attrs, "name"));
						if (selfClose) {
							if (activeBoneName.empty()) currentBoneDefault = activeBone;
							else namedBoneTemplates[activeBoneName] = activeBone;
						} else {
							scope = Scope::kBoneDefault;
							nestedDepth = 0;
						}
					} else if (tag == "bone") {
						activeBoneName = std::string(FindAttr(attrs, "name"));
						auto tpl = FindAttr(attrs, "template");
						if (!tpl.empty()) {
							if (auto it = namedBoneTemplates.find(std::string(tpl)); it != namedBoneTemplates.end()) {
								activeBone = it->second;
							} else {
								activeBone = currentBoneDefault;
							}
						} else {
							activeBone = currentBoneDefault;
						}
						if (selfClose) {
							commitBone();
						} else {
							scope = Scope::kBone;
							nestedDepth = 0;
						}
					} else if (tag == "generic-constraint-default") {
						activeCst = ConstraintTemplate{};
						auto ext = FindAttr(attrs, "extends");
						if (!ext.empty()) {
							if (auto it = namedCstTemplates.find(std::string(ext)); it != namedCstTemplates.end()) {
								activeCst = it->second;
							}
						}
						activeCstTplName = std::string(FindAttr(attrs, "name"));
						if (selfClose) {
							if (activeCstTplName.empty()) currentCstDefault = activeCst;
							else namedCstTemplates[activeCstTplName] = activeCst;
						} else {
							scope = Scope::kCstDefault;
							nestedDepth = 0;
						}
					} else if (tag == "generic-constraint") {
						activeCstA = std::string(FindAttr(attrs, "bodyA"));
						activeCstB = std::string(FindAttr(attrs, "bodyB"));
						auto tpl = FindAttr(attrs, "template");
						if (!tpl.empty()) {
							if (auto it = namedCstTemplates.find(std::string(tpl)); it != namedCstTemplates.end()) {
								activeCst = it->second;
							} else {
								activeCst = currentCstDefault;
							}
						} else {
							activeCst = currentCstDefault;
						}
						if (selfClose) {
							commitCst();
						} else {
							scope = Scope::kCst;
							nestedDepth = 0;
						}
					}
				} else {
					if (nestedDepth == 0) {
						if ((scope == Scope::kBoneDefault || scope == Scope::kBone) &&
							(tag == "mass" || tag == "gravity-factor" || tag == "linearDamping" || tag == "angularDamping")) {
							if (!selfClose) {
								openLeafTag = tag;
								leafTextStart = i;
							}
						} else if (scope == Scope::kCstDefault || scope == Scope::kCst) {
							if (tag == "useLinearReferenceFrameA") {
								if (!selfClose) {
									openLeafTag = tag;
									leafTextStart = i;
								}
							} else {
								ApplyCstTag(activeCst, tag, attrs);
							}
						}
					}
					if (!selfClose) {
						++nestedDepth;
					}
				}
			} else {
				if (scope != Scope::kRoot) {
					if (nestedDepth > 0) {
						--nestedDepth;
					} else {
						if (scope == Scope::kBoneDefault && tag == "bone-default") {
							if (activeBoneName.empty()) currentBoneDefault = activeBone;
							else namedBoneTemplates[activeBoneName] = activeBone;
							scope = Scope::kRoot;
						} else if (scope == Scope::kBone && tag == "bone") {
							commitBone();
							scope = Scope::kRoot;
						} else if (scope == Scope::kCstDefault && tag == "generic-constraint-default") {
							if (activeCstTplName.empty()) currentCstDefault = activeCst;
							else namedCstTemplates[activeCstTplName] = activeCst;
							scope = Scope::kRoot;
						} else if (scope == Scope::kCst && tag == "generic-constraint") {
							commitCst();
							scope = Scope::kRoot;
						}
					}
				}
			}
		}

		if (!sawSystem) {
			if (a_err) *a_err = "Missing <system> root element";
			return false;
		}
		return true;
	}

	bool ParseSmpXmlFile(const std::string& a_path, XmlSystemData& a_out, std::string* a_err)
	{
		std::ifstream ifs(a_path, std::ios::binary);
		if (!ifs) {
			if (a_err) *a_err = "Failed to open file: " + a_path;
			return false;
		}
		std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
		if (text.empty()) {
			if (a_err) *a_err = "File is empty: " + a_path;
			return false;
		}
		return ParseSmpXmlText(text, a_out, a_err);
	}

	bool BuildAnchorPresetFromSystems(
		const std::vector<std::string>&   a_labels,
		const std::vector<XmlSystemData>& a_systems,
		const std::vector<float>&         a_positions,
		AnchorPreset&                     a_out,
		std::string*                      a_err)
	{
		a_out = {};
		const auto n = a_systems.size();
		if (n < 2) {
			if (a_err) *a_err = "At least 2 anchor XMLs are required";
			return false;
		}

		std::vector<float> pos = a_positions;
		if (pos.empty()) {
			pos.resize(n);
			for (std::size_t i = 0; i < n; ++i) {
				pos[i] = static_cast<float>(i) / static_cast<float>(n - 1);
			}
		} else if (pos.size() != n) {
			if (a_err) *a_err = "anchorPositions count does not match xmlPaths count";
			return false;
		}

		std::vector<std::size_t> order(n);
		std::iota(order.begin(), order.end(), 0);
		std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
			return pos[a] < pos[b];
		});

		a_out.positions.reserve(n);
		a_out.sourcePaths.reserve(n);
		for (auto idx : order) {
			a_out.positions.push_back(pos[idx]);
			a_out.sourcePaths.push_back(idx < a_labels.size() ? a_labels[idx] : ("anchor_" + std::to_string(idx)));
		}

		// Collect bones present and dynamic in all anchors.
		const auto& baseSys = a_systems[order[0]];
		for (const auto& [bname, b0] : baseSys.bones) {
			if (!b0.isDynamic) continue;
			bool                         presentInAll = true;
			std::vector<BoneParamValues> vals;
			vals.reserve(n);
			for (auto idx : order) {
				auto it = a_systems[idx].bones.find(bname);
				if (it == a_systems[idx].bones.end() || !it->second.isDynamic) {
					presentInAll = false;
					break;
				}
				vals.push_back(it->second.params);
			}
			if (!presentInAll) continue;

			std::uint32_t diffMask = 0;
			for (std::size_t i = 1; i < n; ++i) {
				if (std::fabs(vals[i].gravityFactor - vals[0].gravityFactor) > kDiffEps) diffMask |= kBoneMaskGravity;
				if (std::fabs(vals[i].linDamping - vals[0].linDamping) > kDiffEps) diffMask |= kBoneMaskLinDamp;
				if (std::fabs(vals[i].angDamping - vals[0].angDamping) > kDiffEps) diffMask |= kBoneMaskAngDamp;
			}
			if (diffMask == 0) continue;

			BoneTrack tr{};
			tr.boneName = bname;
			tr.diffMask = diffMask;
			tr.values = std::move(vals);
			a_out.boneIndex[bname] = a_out.boneTracks.size();
			a_out.boneTracks.push_back(std::move(tr));
		}

		// Collect constraints present in all anchors (by unordered bone pair).
		for (const auto& [key, c0] : baseSys.constraints) {
			bool                               presentInAll = true;
			bool                               hasTrue = false;
			bool                               hasFalse = false;
			std::uint32_t                      commonMask = c0.params.fieldMask;
			std::vector<ConstraintParamValues> vals;
			vals.reserve(n);
			for (auto idx : order) {
				auto it = a_systems[idx].constraints.find(key);
				if (it == a_systems[idx].constraints.end()) {
					presentInAll = false;
					break;
				}
				const auto& ce = it->second;
				if (ce.hasRefFrameA) {
					if (ce.useLinearReferenceFrameA) hasTrue = true;
					else hasFalse = true;
				}
				commonMask &= ce.params.fieldMask;
				vals.push_back(ce.params);
			}
			if (!presentInAll) continue;

			const bool mismatch = (hasTrue && hasFalse);
			if (mismatch) {
				++a_out.refFrameMismatchCount;
				a_out.warnings.push_back(
					"useLinearReferenceFrameA mismatch on '" + c0.boneA + "' <-> '" + c0.boneB +
					"' (will NOT be flipped at runtime)");
			}

			std::uint32_t diffMask = 0;
			for (std::size_t i = 1; i < n; ++i) {
				if ((commonMask & kCstMaskLinLo) && Vec3Differs(vals[i].linLo, vals[0].linLo)) diffMask |= kCstMaskLinLo;
				if ((commonMask & kCstMaskLinHi) && Vec3Differs(vals[i].linHi, vals[0].linHi)) diffMask |= kCstMaskLinHi;
				if ((commonMask & kCstMaskLinStiff) && Vec3Differs(vals[i].linStiff, vals[0].linStiff)) diffMask |= kCstMaskLinStiff;
				if ((commonMask & kCstMaskLinDamp) && Vec3Differs(vals[i].linDamp, vals[0].linDamp)) diffMask |= kCstMaskLinDamp;
				if ((commonMask & kCstMaskLinEq) && Vec3Differs(vals[i].linEq, vals[0].linEq)) diffMask |= kCstMaskLinEq;
				if ((commonMask & kCstMaskAngLo) && Vec3Differs(vals[i].angLo, vals[0].angLo)) diffMask |= kCstMaskAngLo;
				if ((commonMask & kCstMaskAngHi) && Vec3Differs(vals[i].angHi, vals[0].angHi)) diffMask |= kCstMaskAngHi;
				if ((commonMask & kCstMaskAngStiff) && Vec3Differs(vals[i].angStiff, vals[0].angStiff)) diffMask |= kCstMaskAngStiff;
				if ((commonMask & kCstMaskAngDamp) && Vec3Differs(vals[i].angDamp, vals[0].angDamp)) diffMask |= kCstMaskAngDamp;
				if ((commonMask & kCstMaskAngEq) && Vec3Differs(vals[i].angEq, vals[0].angEq)) diffMask |= kCstMaskAngEq;
			}
			if (diffMask == 0) continue;

			ConstraintTrack tr{};
			tr.pairKey = key;
			tr.boneA = c0.boneA;
			tr.boneB = c0.boneB;
			tr.diffMask = diffMask;
			tr.refFrameMismatch = mismatch;
			tr.values = std::move(vals);
			a_out.constraintIndex[key] = a_out.constraintTracks.size();
			a_out.constraintTracks.push_back(std::move(tr));
		}

		// Stable deterministic order for display/logging.
		std::sort(a_out.boneTracks.begin(), a_out.boneTracks.end(),
			[](const BoneTrack& a, const BoneTrack& b) { return a.boneName < b.boneName; });
		a_out.boneIndex.clear();
		for (std::size_t i = 0; i < a_out.boneTracks.size(); ++i) {
			a_out.boneIndex[a_out.boneTracks[i].boneName] = i;
		}
		std::sort(a_out.constraintTracks.begin(), a_out.constraintTracks.end(),
			[](const ConstraintTrack& a, const ConstraintTrack& b) { return a.pairKey < b.pairKey; });
		a_out.constraintIndex.clear();
		for (std::size_t i = 0; i < a_out.constraintTracks.size(); ++i) {
			a_out.constraintIndex[a_out.constraintTracks[i].pairKey] = i;
		}
		return true;
	}

	bool BuildAnchorPresetFromFiles(
		const std::vector<std::string>& a_paths,
		const std::vector<float>&       a_positions,
		AnchorPreset&                   a_out,
		std::string*                    a_err)
	{
		if (a_paths.size() < 2) {
			if (a_err) *a_err = "At least 2 anchor XML files are required";
			return false;
		}
		std::vector<XmlSystemData> systems;
		systems.reserve(a_paths.size());
		for (const auto& p : a_paths) {
			XmlSystemData sys{};
			if (!ParseSmpXmlFile(p, sys, a_err)) {
				return false;
			}
			systems.push_back(std::move(sys));
		}
		return BuildAnchorPresetFromSystems(a_paths, systems, a_positions, a_out, a_err);
	}
}
