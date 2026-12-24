#include "PCH.h"

#include "IFsmpDynamicParams.h"
#include "Menu.h"
#include "Papyrus.h"
#include "ProbeBackend.h"

#include <Windows.h>
#include <format>

namespace
{
	void SetupLogging()
	{
		auto path = logger::log_directory();
		if (!path) {
			return;
		}
		*path /= "FSMPDynamicParams.log"sv;
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
	}

	void OnClientQueryMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg || a_msg->type != FDP_MSG_QUERY_API_V1) {
			return;
		}
		if (a_msg->data && a_msg->dataLen >= sizeof(const FdpApiV1*)) {
			*static_cast<const FdpApiV1**>(a_msg->data) = FDP::GetPublicApiV1();
		}
	}

	void LogOpenPapyrusStatus()
	{
		using GetPluginVerFn = const char* (__stdcall*)();
		for (const char* dllName : { "OpenPapyrusVR.dll", "OpenPapyrus.dll" }) {
			if (auto* mod = GetModuleHandleA(dllName)) {
				const char* ver = nullptr;
				if (auto* fn = reinterpret_cast<GetPluginVerFn>(GetProcAddress(mod, "GetPluginVersion"))) {
					ver = fn();
				}
				logger::info("[Papyrus] Detected {} (version={}); native bindings follow OpenPapyrus update-window scheduling",
					dllName, (ver && *ver) ? ver : "unknown");
				return;
			}
		}
	}

	void OnSkseMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			LogOpenPapyrusStatus();
			FDP::ProbeBackend::GetSingleton().OnPostLoad();
			if (auto* msg = SKSE::GetMessagingInterface()) {
				const bool ok = msg->RegisterListener(nullptr, OnClientQueryMessage);
				logger::info("[API] RegisterListener(nullptr) for FDP_MSG_QUERY_API_V1 at kPostLoad = {}", ok);
			}
			break;
		case SKSE::MessagingInterface::kPostPostLoad:
			if (auto* msg = SKSE::GetMessagingInterface()) {
				auto* api = const_cast<FdpApiV1*>(FDP::GetPublicApiV1());
				msg->Dispatch(FDP_MSG_API_V1, api, sizeof(FdpApiV1), nullptr);
			}
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			FDP::ProbeBackend::GetSingleton().OnDataLoaded();
			FDP::Menu::Register();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			FDP::ProbeBackend::GetSingleton().OnPreLoadGame();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			FDP::ProbeBackend::GetSingleton().OnPostLoadGame();
			break;
		default:
			break;
		}
	}
}

#if defined(ENABLE_SKYRIM_VR) && !defined(ENABLE_SKYRIM_SE) && !defined(ENABLE_SKYRIM_AE)
	constexpr auto        kStructCompat = SKSE::StructCompatibility::Independent;
	constexpr auto        kRuntimeCompat = SKSE::VersionIndependence::AddressLibrary;
	constexpr auto        kMinSkseVersion = REL::Version{ 0, 2, 0, 12 };
	constexpr const char* kBuildFlavour = "VR-only";
#elif defined(ENABLE_SKYRIM_AE)
	constexpr auto        kStructCompat = SKSE::StructCompatibility::Independent;
	constexpr auto        kRuntimeCompat = SKSE::VersionIndependence::AddressLibrary;
	constexpr auto        kMinSkseVersion = REL::Version{ 0, 2, 0, 20 };
	constexpr const char* kBuildFlavour = "SE+AE multi-runtime";
#else
	constexpr auto        kStructCompat = SKSE::StructCompatibility::Dependent;
	constexpr auto        kRuntimeCompat = SKSE::VersionIndependence::AddressLibraryPre1_6_629;
	constexpr auto        kMinSkseVersion = REL::Version{ 0, 2, 0, 20 };
	constexpr const char* kBuildFlavour = "SE-only";
#endif

SKSEPluginInfo(
	.Version = REL::Version{ 1, 2, 0, 0 },
	.Name = "FSMPDynamicParams"sv,
	.Author = "RandyLua"sv,
	.SupportEmail = ""sv,
	.StructCompatibility = kStructCompat,
	.RuntimeCompatibility = kRuntimeCompat,
	.MinimumSKSEVersion = kMinSkseVersion)

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	SetupLogging();

	const auto ver = REL::Module::get().version();
	logger::info("{} v{} [{}] loading (runtime {})",
		FDP::kPluginName, FDP::kVersionStr, kBuildFlavour, ver.string());

	const bool runningVR = (ver[1] == 4);
#if defined(ENABLE_SKYRIM_VR) && !defined(ENABLE_SKYRIM_SE) && !defined(ENABLE_SKYRIM_AE)
	if (!runningVR) {
		const auto msg = std::format(
			"[{}] Detected non-VR Skyrim runtime ({}) for the VR-only build. Please install the SE/AE build from the FOMOD.",
			FDP::kPluginName, ver.string());
		logger::error("{}", msg);
		SKSE::stl::report_and_fail(msg);
	}
#else
	if (runningVR) {
		const auto msg = std::format(
			"[{}] Detected Skyrim VR runtime ({}) for a non-VR build. Please install the Skyrim VR build from the FOMOD.",
			FDP::kPluginName, ver.string());
		logger::error("{}", msg);
		SKSE::stl::report_and_fail(msg);
	}
#endif

	FDP::ProbeBackend::GetSingleton().OnPluginLoad();

	if (auto* papyrus = SKSE::GetPapyrusInterface()) {
		const bool ok = papyrus->Register(FDP::Papyrus::RegisterFunctions);
		logger::info("[Papyrus] Registered '{}' native bindings = {}", FDP::kPluginName, ok);
	}

	if (auto* messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnSkseMessage);
	}

	return true;
}
