#include "PCH.h"
#include "Menu.h"

#include "ProbeBackend.h"

#if defined(FDP_WITH_MENU)
#include "SKSEMenuFramework.h"
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace FDP::Menu
{
#if defined(FDP_WITH_MENU)
	namespace
	{
		const ImGuiMCP::ImVec4 kColGreen{ 0.35f, 0.95f, 0.45f, 1.0f };
		const ImGuiMCP::ImVec4 kColYellow{ 1.0f, 0.85f, 0.35f, 1.0f };
		const ImGuiMCP::ImVec4 kColRed{ 0.95f, 0.40f, 0.35f, 1.0f };
		const ImGuiMCP::ImVec4 kColCyan{ 0.45f, 0.85f, 1.0f, 1.0f };
		const ImGuiMCP::ImVec4 kColGrey{ 0.70f, 0.70f, 0.70f, 1.0f };

		char          g_filter[96]{};
		bool          g_onlyDynamic{ true };
		bool          g_onlyPlayer{ false };
		bool          g_hideAutoRename{ true };
		std::uint32_t g_targetFormId{ 0x14 };
		char          g_targetFormBuf[16]{ "00000014" };
		std::string   g_uiNotice;

		// Single bone/constraint edit scratchpad
		std::string     g_editBoneName;
		BoneParamValues g_editBoneVal{};
		bool            g_editBoneActive{ false };

		std::string           g_editCstA;
		std::string           g_editCstB;
		ConstraintParamValues g_editCstVal{};
		bool                  g_editCstActive{ false };

		// Anchor preset tester scratchpad
		char          g_xmlPaths[4][260]{ {}, {}, {}, {} };
		std::uint32_t g_selectedPreset{ 0 };
		float         g_manualT{ 0.0f };
		bool          g_presetApplied{ false };

		void SetTargetFormId(std::uint32_t a_fid)
		{
			if (a_fid == 0) return;
			g_targetFormId = a_fid;
			std::snprintf(g_targetFormBuf, sizeof(g_targetFormBuf), "%08X", a_fid);
		}

		bool ContainsCaseInsensitive(std::string_view a_hay, std::string_view a_needle)
		{
			if (a_needle.empty()) return true;
			auto toLower = [](unsigned char c) -> unsigned char {
				return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
			};
			for (std::size_t i = 0; i + a_needle.size() <= a_hay.size(); ++i) {
				bool ok = true;
				for (std::size_t j = 0; j < a_needle.size(); ++j) {
					if (toLower(static_cast<unsigned char>(a_hay[i + j])) !=
						toLower(static_cast<unsigned char>(a_needle[j]))) {
						ok = false;
						break;
					}
				}
				if (ok) return true;
			}
			return false;
		}

		void DrawHeader(const BackendStatus& a_st, const char* a_subtitle)
		{
			ImGuiMCP::Text("%s v%s  (%s)", kPluginName, kVersionStr, a_subtitle);
			ImGuiMCP::SameLine();
			const ImGuiMCP::ImVec4 stateCol =
				(a_st.state == BackendState::kReady) ? kColGreen :
				(a_st.state == BackendState::kWaitingForFsmp || a_st.state == BackendState::kVerifyingFallback) ? kColYellow : kColRed;
			ImGuiMCP::TextColored(stateCol, "[%s]", BackendStateToString(a_st.state));
			if (a_st.state == BackendState::kReady && a_st.isFallbackProfile) {
				ImGuiMCP::SameLine();
				ImGuiMCP::TextColored(kColCyan, "[Verified RTTI Fallback]");
			}
			ImGuiMCP::TextColored(kColGrey, "Detail: %s", a_st.reason.c_str());

			if (!g_uiNotice.empty()) {
				ImGuiMCP::TextColored(kColCyan, "Notice: %s", g_uiNotice.c_str());
			}
			ImGuiMCP::Separator();
		}

		void DrawTargetSelector()
		{
			ImGuiMCP::SetNextItemWidth(110.0f);
			if (ImGuiMCP::InputText("Target FormID (hex)", g_targetFormBuf, sizeof(g_targetFormBuf))) {
				char* end = nullptr;
				auto  v = std::strtoul(g_targetFormBuf, &end, 16);
				if (end != g_targetFormBuf && v != 0) {
					g_targetFormId = static_cast<std::uint32_t>(v);
				}
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Player (00000014)")) {
				SetTargetFormId(0x14);
			}
			ImGuiMCP::SameLine();
			ImGuiMCP::TextColored(kColGrey, "Active target: %08X", g_targetFormId);
		}

		void __stdcall RenderProbePage()
		{
			auto&      backend = ProbeBackend::GetSingleton();
			const auto st = backend.GetStatus();
			DrawHeader(st, "Probe & Inspector");

			if (st.module.loaded) {
				const char* modName = st.module.moduleNameUtf8.empty() ? "hdtsmp64.dll" : st.module.moduleNameUtf8.c_str();
				ImGuiMCP::Text("FSMP DLL: %s  base=0x%llX  size=%llu B  |  Profile: %s (%s)",
					modName,
					static_cast<unsigned long long>(st.module.baseAddress),
					static_cast<unsigned long long>(st.module.fileSize),
					st.hasOffsets ? st.offsetLabel.c_str() : "NONE",
					st.hasOffsets ? st.offsetSource.c_str() : "-");
				ImGuiMCP::TextColored(kColGrey, "  fileVer=%s  skseVer=%s  pdb=%s (%s)  rtti=[%s]",
					st.module.fileVersion.empty() ? "-" : st.module.fileVersion.c_str(),
					st.module.sksePluginVersion.empty() ? "-" : st.module.sksePluginVersion.c_str(),
					st.module.pdbName.empty() ? "-" : st.module.pdbName.c_str(),
					st.module.pdbGuidAge.empty() ? "-" : st.module.pdbGuidAge.c_str(),
					st.rttiSummary.empty() ? "not-scanned" : st.rttiSummary.c_str());
			} else {
				ImGuiMCP::TextColored(kColRed, "FSMP DLL: hdtsmp64.dll not loaded");
			}

			if (st.hasInterface) {
				ImGuiMCP::Text("PluginInterface: v%s  |  Bullet: v%s  |  PreStep ticks: %llu  |  Snapshots: %llu",
					st.ifaceVersion.c_str(), st.bulletVersion.c_str(),
					static_cast<unsigned long long>(st.preStepCount),
					static_cast<unsigned long long>(st.lastCaptureSeq));
			}

			if (ImGuiMCP::Button("Refresh Snapshot")) {
				backend.RefreshPlayerRootsFromMainThread();
				backend.RequestCapture(false);
				g_uiNotice = "Snapshot queued. Close menu briefly if physics is paused.";
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Capture & Dump to Log")) {
				backend.RefreshPlayerRootsFromMainThread();
				backend.RequestCapture(true);
				g_uiNotice = "Snapshot + log dump queued. Close menu briefly.";
			}
			if (st.capturePending) {
				ImGuiMCP::SameLine();
				ImGuiMCP::TextColored(kColYellow, "Pending: close menu briefly to capture");
			}

			ImGuiMCP::Checkbox("Dynamic only", &g_onlyDynamic);
			ImGuiMCP::SameLine();
			ImGuiMCP::Checkbox("Player only", &g_onlyPlayer);
			ImGuiMCP::SameLine();
			ImGuiMCP::Checkbox("Hide AutoRename", &g_hideAutoRename);

			ImGuiMCP::SetNextItemWidth(260.0f);
			ImGuiMCP::InputText("Name filter", g_filter, sizeof(g_filter));

			const auto snap = backend.GetLatestSnapshot();
			if (snap.captureSeq == 0) {
				ImGuiMCP::TextColored(kColYellow, "No snapshot captured yet. Close the menu briefly so physics can step.");
				return;
			}

			ImGuiMCP::TextColored(kColCyan,
				"Snapshot #%llu (step=%llu, dt=%.4f): cols=%d, rb=%d, bones=%d, dyn=%d, D6S2=%d, skels=%d%s",
				static_cast<unsigned long long>(snap.captureSeq),
				static_cast<unsigned long long>(snap.preStepFrame),
				snap.timeStep,
				snap.totalCollisionObjects, snap.rigidBodyCount, snap.skyrimBoneCount,
				snap.dynamicBoneCount, snap.d6Spring2Count, snap.uniqueSkeletonCount,
				snap.truncated ? " [TRUNCATED]" : "");

			if (ImGuiMCP::CollapsingHeader("Skeletons", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				const auto flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg |
				                   ImGuiMCP::ImGuiTableFlags_Resizable;
				if (ImGuiMCP::BeginTable("##skels", 7, flags)) {
					ImGuiMCP::TableSetupColumn("Ptr", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 118.0f);
					ImGuiMCP::TableSetupColumn("Node Name", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
					ImGuiMCP::TableSetupColumn("FormID", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 76.0f);
					ImGuiMCP::TableSetupColumn("Owner", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 86.0f);
					ImGuiMCP::TableSetupColumn("Bones", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 48.0f);
					ImGuiMCP::TableSetupColumn("Dyn", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 42.0f);
					ImGuiMCP::TableSetupColumn("Act", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 56.0f);
					ImGuiMCP::TableHeadersRow();
					for (std::size_t i = 0; i < snap.skeletons.size(); ++i) {
						const auto& sk = snap.skeletons[i];
						ImGuiMCP::TableNextRow();
						ImGuiMCP::TableSetColumnIndex(0); ImGuiMCP::Text("0x%llX", static_cast<unsigned long long>(sk.ptr));
						ImGuiMCP::TableSetColumnIndex(1); ImGuiMCP::TextUnformatted(sk.nodeName.empty() ? "<unnamed>" : sk.nodeName.c_str());
						ImGuiMCP::TableSetColumnIndex(2); ImGuiMCP::Text("%08X", sk.actorFormId);
						ImGuiMCP::TableSetColumnIndex(3); ImGuiMCP::TextColored(sk.isPlayerMatched ? kColGreen : kColGrey, "%s", sk.matchSource.c_str());
						ImGuiMCP::TableSetColumnIndex(4); ImGuiMCP::Text("%d", sk.boneCount);
						ImGuiMCP::TableSetColumnIndex(5); ImGuiMCP::Text("%d", sk.dynamicBoneCount);
						ImGuiMCP::TableSetColumnIndex(6);
						ImGuiMCP::PushID(20000 + static_cast<int>(i));
						if (sk.actorFormId != 0 && ImGuiMCP::SmallButton("Select")) {
							SetTargetFormId(sk.actorFormId);
							g_uiNotice = "Selected target actor " + std::string(g_targetFormBuf);
						}
						ImGuiMCP::PopID();
					}
					ImGuiMCP::EndTable();
				}
			}

			if (ImGuiMCP::CollapsingHeader("Bones (SkyrimBone)", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				const auto flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg |
				                   ImGuiMCP::ImGuiTableFlags_Resizable | ImGuiMCP::ImGuiTableFlags_ScrollY;
				if (ImGuiMCP::BeginTable("##bones", 8, flags, ImGuiMCP::ImVec2(0.0f, 190.0f))) {
					ImGuiMCP::TableSetupColumn("Bone Name", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
					ImGuiMCP::TableSetupColumn("FormID", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 74.0f);
					ImGuiMCP::TableSetupColumn("Ply", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 30.0f);
					ImGuiMCP::TableSetupColumn("Grav", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 48.0f);
					ImGuiMCP::TableSetupColumn("LinD", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 48.0f);
					ImGuiMCP::TableSetupColumn("AngD", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 48.0f);
					ImGuiMCP::TableSetupColumn("Csts", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 36.0f);
					ImGuiMCP::TableSetupColumn("Act", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 50.0f);
					ImGuiMCP::TableHeadersRow();

					int shown = 0;
					for (const auto& b : snap.bones) {
						if (g_onlyDynamic && !b.isDynamic) continue;
						if (g_onlyPlayer && !b.isPlayerMatched) continue;
						if (g_hideAutoRename && b.isAutoRename) continue;
						if (!ContainsCaseInsensitive(b.name, g_filter)) continue;
						ImGuiMCP::TableNextRow();
						ImGuiMCP::TableSetColumnIndex(0); ImGuiMCP::TextUnformatted(b.name.c_str());
						ImGuiMCP::TableSetColumnIndex(1); ImGuiMCP::Text("%08X", b.actorFormId);
						ImGuiMCP::TableSetColumnIndex(2); ImGuiMCP::TextColored(b.isPlayerMatched ? kColGreen : kColGrey, "%d", b.isPlayerMatched ? 1 : 0);
						ImGuiMCP::TableSetColumnIndex(3); ImGuiMCP::Text("%.3f", b.gravityFactor);
						ImGuiMCP::TableSetColumnIndex(4); ImGuiMCP::Text("%.3f", b.linDamping);
						ImGuiMCP::TableSetColumnIndex(5); ImGuiMCP::Text("%.3f", b.angDamping);
						ImGuiMCP::TableSetColumnIndex(6); ImGuiMCP::Text("%d", b.constraintCount);
						ImGuiMCP::TableSetColumnIndex(7);
						ImGuiMCP::PushID(shown);
						if (ImGuiMCP::SmallButton("Edit")) {
							if (b.actorFormId != 0) SetTargetFormId(b.actorFormId);
							g_editBoneName = b.name;
							g_editBoneVal.fieldMask = FDP_BONE_ALL;
							g_editBoneVal.gravityFactor = b.gravityFactor;
							g_editBoneVal.linDamping = b.linDamping;
							g_editBoneVal.angDamping = b.angDamping;
							g_editBoneActive = false;
							g_uiNotice = "Loaded bone '" + b.name + "' into Live Tweaker.";
						}
						ImGuiMCP::PopID();
						if (++shown >= 300) break;
					}
					ImGuiMCP::EndTable();
				}
			}

			if (ImGuiMCP::CollapsingHeader("Constraints (btGeneric6DofSpring2)", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				const auto flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg |
				                   ImGuiMCP::ImGuiTableFlags_Resizable | ImGuiMCP::ImGuiTableFlags_ScrollY;
				if (ImGuiMCP::BeginTable("##csts", 6, flags, ImGuiMCP::ImVec2(0.0f, 200.0f))) {
					ImGuiMCP::TableSetupColumn("Body A", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
					ImGuiMCP::TableSetupColumn("Body B", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
					ImGuiMCP::TableSetupColumn("FormID", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 74.0f);
					ImGuiMCP::TableSetupColumn("Ang Lo..Hi", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 190.0f);
					ImGuiMCP::TableSetupColumn("Ang Stiff", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 124.0f);
					ImGuiMCP::TableSetupColumn("Act", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 50.0f);
					ImGuiMCP::TableHeadersRow();

					int shown = 0;
					for (const auto& c : snap.constraints) {
						if (g_onlyPlayer && !c.isPlayerMatched) continue;
						if (g_hideAutoRename && c.isAutoRename) continue;
						if (!ContainsCaseInsensitive(c.boneA, g_filter) && !ContainsCaseInsensitive(c.boneB, g_filter)) continue;
						ImGuiMCP::TableNextRow();
						ImGuiMCP::TableSetColumnIndex(0); ImGuiMCP::TextUnformatted(c.boneA.c_str());
						ImGuiMCP::TableSetColumnIndex(1); ImGuiMCP::TextUnformatted(c.boneB.c_str());
						ImGuiMCP::TableSetColumnIndex(2); ImGuiMCP::Text("%08X", c.actorFormId);
						ImGuiMCP::TableSetColumnIndex(3);
						ImGuiMCP::Text("(%.2f,%.2f,%.2f)..(%.2f,%.2f,%.2f)",
							c.angLo[0], c.angLo[1], c.angLo[2], c.angHi[0], c.angHi[1], c.angHi[2]);
						ImGuiMCP::TableSetColumnIndex(4);
						ImGuiMCP::Text("%.1f, %.1f, %.1f", c.angStiff[0], c.angStiff[1], c.angStiff[2]);
						ImGuiMCP::TableSetColumnIndex(5);
						ImGuiMCP::PushID(10000 + shown);
						if (ImGuiMCP::SmallButton("Edit")) {
							if (c.actorFormId != 0) SetTargetFormId(c.actorFormId);
							g_editCstA = c.boneA;
							g_editCstB = c.boneB;
							g_editCstVal.fieldMask = FDP_CST_ALL;
							g_editCstVal.linLo = c.linLo;
							g_editCstVal.linHi = c.linHi;
							g_editCstVal.linStiff = c.linStiff;
							g_editCstVal.linDamp = c.linDamp;
							g_editCstVal.linEq = c.linEq;
							g_editCstVal.angLo = c.angLo;
							g_editCstVal.angHi = c.angHi;
							g_editCstVal.angStiff = c.angStiff;
							g_editCstVal.angDamp = c.angDamp;
							g_editCstVal.angEq = c.angEq;
							g_editCstActive = false;
							g_uiNotice = "Loaded constraint '" + c.boneA + " <-> " + c.boneB + "' into Live Tweaker.";
						}
						ImGuiMCP::PopID();
						if (++shown >= 300) break;
					}
					ImGuiMCP::EndTable();
				}
			}
		}

		void __stdcall RenderTweakerPage()
		{
			auto&      backend = ProbeBackend::GetSingleton();
			const auto st = backend.GetStatus();
			DrawHeader(st, "Live Tweaker - Multi-Actor");

			bool globalOn = st.globalEnabled;
			if (ImGuiMCP::Checkbox("Global Enable Live Writes (C-API & UI)", &globalOn)) {
				backend.SetGlobalEnabled(globalOn);
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Restore Target")) {
				backend.ClearActorAll(g_targetFormId, true);
				g_editBoneActive = false;
				g_editCstActive = false;
				g_presetApplied = false;
				g_uiNotice = "Queued restore for actor " + std::string(g_targetFormBuf) + ". Close menu briefly.";
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Restore All")) {
				backend.RestoreAllOriginals();
				g_editBoneActive = false;
				g_editCstActive = false;
				g_presetApplied = false;
				g_uiNotice = "Queued restore for ALL actors. Close menu briefly.";
			}

			ImGuiMCP::TextColored(kColGrey,
				"Active actors=%u | Presets=%u | Last write step=%llu (bones=%d, csts=%d) | Saved orig: bones=%u, csts=%u",
				st.writeStats.activeActors, st.writeStats.activePresets,
				static_cast<unsigned long long>(st.writeStats.lastWriteFrame),
				st.writeStats.appliedBones, st.writeStats.appliedConstraints,
				st.writeStats.savedOriginalsBones, st.writeStats.savedOriginalsConstraints);

			DrawTargetSelector();
			ImGuiMCP::Separator();

			if (ImGuiMCP::CollapsingHeader("Single Bone Override", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				if (g_editBoneName.empty()) {
					ImGuiMCP::TextColored(kColGrey, "No bone selected. Click 'Edit' on any bone in Probe & Inspector.");
				} else {
					ImGuiMCP::Text("Target Bone: %s", g_editBoneName.c_str());
					bool changed = false;
					ImGuiMCP::SetNextItemWidth(280.0f);
					if (ImGuiMCP::SliderFloat("Gravity Factor", &g_editBoneVal.gravityFactor, -2.0f, 3.0f, "%.3f")) changed = true;
					ImGuiMCP::SetNextItemWidth(280.0f);
					if (ImGuiMCP::SliderFloat("Linear Damping", &g_editBoneVal.linDamping, 0.0f, 0.999f, "%.3f")) changed = true;
					ImGuiMCP::SetNextItemWidth(280.0f);
					if (ImGuiMCP::SliderFloat("Angular Damping", &g_editBoneVal.angDamping, 0.0f, 0.999f, "%.3f")) changed = true;

					if (ImGuiMCP::Button("Apply Bone") || (changed && g_editBoneActive)) {
						g_editBoneVal.fieldMask = FDP_BONE_ALL;
						backend.SetBoneOverride(g_targetFormId, g_editBoneName, g_editBoneVal);
						g_editBoneActive = true;
					}
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Clear Bone")) {
						backend.ClearBoneOverride(g_targetFormId, g_editBoneName);
						g_editBoneActive = false;
					}
					if (g_editBoneActive) {
						ImGuiMCP::SameLine();
						ImGuiMCP::TextColored(kColGreen, "Active");
					}
				}
			}

			ImGuiMCP::Separator();

			if (ImGuiMCP::CollapsingHeader("Single Constraint Override (Unordered A <-> B)", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				if (g_editCstA.empty() || g_editCstB.empty()) {
					ImGuiMCP::TextColored(kColGrey, "No constraint selected. Click 'Edit' on any constraint in Probe & Inspector.");
				} else {
					ImGuiMCP::Text("Target Pair: %s  <->  %s", g_editCstA.c_str(), g_editCstB.c_str());
					bool changed = false;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Ang Lower Limit", g_editCstVal.angLo.data(), -3.14f, 3.14f, "%.2f")) changed = true;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Ang Upper Limit", g_editCstVal.angHi.data(), -3.14f, 3.14f, "%.2f")) changed = true;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Ang Stiffness", g_editCstVal.angStiff.data(), 0.0f, 5000.0f, "%.1f")) changed = true;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Ang Damping", g_editCstVal.angDamp.data(), 0.0f, 1000.0f, "%.1f")) changed = true;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Lin Stiffness", g_editCstVal.linStiff.data(), 0.0f, 5000.0f, "%.1f")) changed = true;
					ImGuiMCP::SetNextItemWidth(340.0f);
					if (ImGuiMCP::SliderFloat3("Lin Damping", g_editCstVal.linDamp.data(), 0.0f, 1000.0f, "%.1f")) changed = true;

					if (ImGuiMCP::Button("Apply Constraint") || (changed && g_editCstActive)) {
						g_editCstVal.fieldMask = FDP_CST_ALL;
						backend.SetConstraintOverride(g_targetFormId, g_editCstA, g_editCstB, g_editCstVal);
						g_editCstActive = true;
					}
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Clear Constraint")) {
						backend.ClearConstraintOverride(g_targetFormId, g_editCstA, g_editCstB);
						g_editCstActive = false;
					}
					if (g_editCstActive) {
						ImGuiMCP::SameLine();
						ImGuiMCP::TextColored(kColGreen, "Active");
					}
				}
			}
		}

		void __stdcall RenderPresetsPage()
		{
			auto&      backend = ProbeBackend::GetSingleton();
			const auto st = backend.GetStatus();
			DrawHeader(st, "XML Anchor Presets");

			DrawTargetSelector();
			ImGuiMCP::Separator();

			if (ImGuiMCP::CollapsingHeader("Load New Preset (2-4 XML Anchors)", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				for (int i = 0; i < 4; ++i) {
					char label[24];
					std::snprintf(label, sizeof(label), "Anchor XML %d", i + 1);
					ImGuiMCP::SetNextItemWidth(520.0f);
					ImGuiMCP::InputText(label, g_xmlPaths[i], sizeof(g_xmlPaths[i]));
				}
				if (ImGuiMCP::Button("Fill SAC 4-XML")) {
					std::snprintf(g_xmlPaths[0], sizeof(g_xmlPaths[0]), "Data/SKSE/Plugins/hdtSkinnedMeshConfigs/SAC_Flaccid.xml");
					std::snprintf(g_xmlPaths[1], sizeof(g_xmlPaths[1]), "Data/SKSE/Plugins/hdtSkinnedMeshConfigs/SAC_Soft.xml");
					std::snprintf(g_xmlPaths[2], sizeof(g_xmlPaths[2]), "Data/SKSE/Plugins/hdtSkinnedMeshConfigs/SAC_Semi.xml");
					std::snprintf(g_xmlPaths[3], sizeof(g_xmlPaths[3]), "Data/SKSE/Plugins/hdtSkinnedMeshConfigs/SAC_Erect.xml");
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Load Preset")) {
					std::vector<std::string> paths;
					for (int i = 0; i < 4; ++i) {
						if (g_xmlPaths[i][0] != '\0') paths.emplace_back(g_xmlPaths[i]);
					}
					std::uint32_t handle = 0;
					PresetSummary sum{};
					std::string   err;
					const auto    rc = backend.CreatePresetFromXmlFiles(paths, {}, handle, &sum, &err);
					if (rc == FDP_OK) {
						g_selectedPreset = handle;
						g_uiNotice = "Loaded preset #" + std::to_string(handle) +
						             " (diffBones=" + std::to_string(sum.diffBoneCount) +
						             ", diffCsts=" + std::to_string(sum.diffConstraintCount) +
						             ", refMismatch=" + std::to_string(sum.refFrameMismatchCount) + ")";
					} else {
						g_uiNotice = "Load failed (" + std::to_string(rc) + "): " + err;
					}
				}
			}

			ImGuiMCP::Separator();

			const auto presets = backend.ListPresets();
			if (ImGuiMCP::CollapsingHeader("Loaded Presets", ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen)) {
				if (presets.empty()) {
					ImGuiMCP::TextColored(kColGrey, "No presets loaded yet.");
				} else {
					for (const auto& p : presets) {
						ImGuiMCP::PushID(30000 + static_cast<int>(p.handle));
						const bool sel = (p.handle == g_selectedPreset);
						ImGuiMCP::TextColored(sel ? kColGreen : kColCyan,
							"#%u  anchors=%u  diffBones=%u  diffCsts=%u  refMismatch=%u",
							p.handle, p.anchorCount, p.diffBoneCount, p.diffConstraintCount, p.refFrameMismatchCount);
						ImGuiMCP::SameLine();
						if (ImGuiMCP::SmallButton("Select")) g_selectedPreset = p.handle;
						ImGuiMCP::SameLine();
						if (ImGuiMCP::SmallButton("Destroy")) {
							backend.DestroyPreset(p.handle);
							if (g_selectedPreset == p.handle) { g_selectedPreset = 0; g_presetApplied = false; }
						}
						for (const auto& w : p.warnings) {
							ImGuiMCP::TextColored(kColYellow, "  [Warn] %s", w.c_str());
						}
						ImGuiMCP::PopID();
					}
				}
			}

			ImGuiMCP::Separator();

			if (g_selectedPreset != 0) {
				auto pp = backend.GetPingPongConfig();
				bool ppChanged = false;
				ImGuiMCP::Text("Drive Preset #%u -> Actor %08X (current pp t=%.3f)",
					g_selectedPreset, g_targetFormId, st.writeStats.pingPongT);

				ImGuiMCP::SetNextItemWidth(320.0f);
				if (ImGuiMCP::SliderFloat("Manual t", &g_manualT, 0.0f, 1.0f, "%.3f")) {
					if (g_presetApplied) {
						backend.SetActorPresetWeight(g_targetFormId, g_selectedPreset, g_manualT);
					}
				}
				if (ImGuiMCP::Button("Apply Preset Weight")) {
					backend.SetActorPresetWeight(g_targetFormId, g_selectedPreset, g_manualT);
					g_presetApplied = true;
					g_uiNotice = "Applied preset weight. Close menu briefly to observe.";
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Clear From Target")) {
					backend.ClearActorPreset(g_targetFormId, g_selectedPreset);
					g_presetApplied = false;
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Clear & Restore Target")) {
					backend.ClearActorAll(g_targetFormId, true);
					g_presetApplied = false;
				}

				if (ImGuiMCP::Checkbox("Auto Ping-Pong", &pp.enabled)) {
					pp.actorFormId = g_targetFormId;
					pp.presetHandle = g_selectedPreset;
					ppChanged = true;
				}
				ImGuiMCP::SameLine();
				ImGuiMCP::SetNextItemWidth(160.0f);
				if (ImGuiMCP::SliderFloat("Speed", &pp.speed, 0.05f, 2.0f, "%.2f")) ppChanged = true;
				ImGuiMCP::SameLine();
				ImGuiMCP::SetNextItemWidth(160.0f);
				if (ImGuiMCP::SliderFloat("Hold (s)", &pp.holdSec, 0.0f, 3.0f, "%.2f")) ppChanged = true;

				if (ppChanged) {
					pp.actorFormId = g_targetFormId;
					pp.presetHandle = g_selectedPreset;
					backend.SetPingPongConfig(pp);
				}
			}
		}
	}
#endif

	void Register()
	{
#if defined(FDP_WITH_MENU)
		if (!SKSEMenuFramework::IsInstalled()) {
			logger::warn("[Menu] SKSEMenuFramework.dll not found; running headless");
			return;
		}
		SKSEMenuFramework::SetSection("FSMP Dynamic Params");
		SKSEMenuFramework::AddSectionItem("Probe & Inspector", RenderProbePage);
		SKSEMenuFramework::AddSectionItem("Live Tweaker", RenderTweakerPage);
		SKSEMenuFramework::AddSectionItem("Anchor Presets", RenderPresetsPage);
		logger::info("[Menu] Registered SKSE Menu Framework pages under 'FSMP Dynamic Params'");
#endif
	}
}
