// SPDX-License-Identifier: GPL-3.0-only
// Minimal example: integrating FSMPDynamicParams C ABI v1.0 into an SKSE plugin.
// Add include/IFsmpDynamicParams.h to your project's include path.

#include "IFsmpDynamicParams.h"

#include <Windows.h>
#include <cstdint>

namespace Example
{
	const FdpApiV1* g_fdp = nullptr;
	uint32_t        g_preset = 0;

	// Call once at kPostPostLoad or kDataLoaded.
	bool ConnectFdp()
	{
		HMODULE mod = GetModuleHandleA(FDP_DLL_NAME);
		if (!mod) {
			return false;
		}
		auto fn = reinterpret_cast<FdpGetApiV1Fn>(GetProcAddress(mod, FDP_EXPORT_GET_API));
		if (!fn) {
			return false;
		}
		const FdpApiV1* api = fn();
		if (!api || api->structSize < sizeof(FdpApiV1) || api->apiVersion != FDP_API_VERSION_1) {
			return false;
		}

		FdpStatusV1 st{};
		st.structSize = sizeof(st);
		if (api->GetStatus(&st) != FDP_OK || !st.ready) {
			return false;
		}

		g_fdp = api;
		return true;
	}

	// Load two or more SMP XML anchors into an interpolation preset.
	bool LoadExamplePreset()
	{
		if (!g_fdp) {
			return false;
		}
		const char* paths[2] = {
			"Data/SKSE/Plugins/hdtSkinnedMeshConfigs/MyMod_Soft.xml",
			"Data/SKSE/Plugins/hdtSkinnedMeshConfigs/MyMod_Firm.xml",
		};
		FdpPresetInfoV1 info{};
		info.structSize = sizeof(info);
		const int32_t rc = g_fdp->CreatePresetFromXmlFiles(paths, 2, nullptr, &g_preset, &info);
		return rc == FDP_OK && g_preset != 0;
	}

	// Update blend weight t in [0.0, 1.0] for an actor (e.g. player = 0x14).
	void UpdateActorWeight(uint32_t actorFormId, float t)
	{
		if (g_fdp && g_preset != 0) {
			g_fdp->SetActorPresetWeight(actorFormId, g_preset, t);
		}
	}

	// Restore an actor's original physics parameters and remove all overrides.
	void ResetActor(uint32_t actorFormId)
	{
		if (g_fdp) {
			g_fdp->ClearActorAll(actorFormId, 1);
		}
	}
}
