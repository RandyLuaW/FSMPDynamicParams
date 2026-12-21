#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>

namespace logger = SKSE::log;
using namespace std::literals;

namespace FDP
{
	inline constexpr const char* kPluginName = "FSMPDynamicParams";
	inline constexpr const char* kVersionStr = "1.1.0";
	inline constexpr const char* kFsmpPluginName = "hdtsmp64";
	inline constexpr const char* kOffsetsDir = "Data/SKSE/Plugins/FSMPDynamicParams/offsets";
	inline constexpr const char* kConfigIniPath = "Data/SKSE/Plugins/FSMPDynamicParams.ini";
}
