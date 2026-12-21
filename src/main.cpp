#include "PCH.h"

#include "IFsmpDynamicParams.h"
#include "Menu.h"
#include "ProbeBackend.h"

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

	void OnSkseMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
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

#if defined(ENABLE_SKYRIM_AE)
	constexpr auto kStructCompat = SKSE::StructCompatibility::Independent;
	constexpr auto kRuntimeCompat = SKSE::VersionIndependence::AddressLibrary;
#else
	constexpr auto kStructCompat = SKSE::StructCompatibility::Dependent;
	constexpr auto kRuntimeCompat = SKSE::VersionIndependence::AddressLibraryPre1_6_629;
#endif

SKSEPluginInfo(
	.Version = REL::Version{ 1, 1, 0, 0 },
	.Name = "FSMPDynamicParams"sv,
	.Author = "RandyLua"sv,
	.SupportEmail = ""sv,
	.StructCompatibility = kStructCompat,
	.RuntimeCompatibility = kRuntimeCompat,
	.MinimumSKSEVersion = REL::Version{ 0, 2, 0, 20 })

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	SetupLogging();

#if defined(ENABLE_SKYRIM_AE)
	constexpr const char* kBuildFlavour = "SE+AE multi-runtime";
#else
	constexpr const char* kBuildFlavour = "SE-only";
#endif
	logger::info("{} v{} [{}] loading (runtime {})",
		FDP::kPluginName, FDP::kVersionStr, kBuildFlavour, REL::Module::get().version().string());

	FDP::ProbeBackend::GetSingleton().OnPluginLoad();

	if (auto* messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnSkseMessage);
	}

	return true;
}
