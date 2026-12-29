#include "hooks.h"
#include "log.h"
#include "version.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
	constexpr auto kSettingsPath = L"Data/SKSE/Plugins/Magnus.ini";

	void OpenLog(bool verbose)
	{
		auto path = SKSE::log::log_directory();
		if (!path)
			return;
		*path /= "Magnus.log";
		auto logger = std::make_shared<spdlog::logger>("Magnus", std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true));
		logger->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
		logger->flush_on(logger->level());
		logger->set_pattern("[%H:%M:%S.%e] [%l] %v");
		spdlog::set_default_logger(std::move(logger));
	}

	magnus::Settings ReadSettings()
	{
		std::ifstream     file(std::filesystem::path(kSettingsPath), std::ios::binary);
		const std::string text{ std::istreambuf_iterator<char>(file), {} };
		return magnus::ParseSettings(text);
	}
}

SKSE_PLUGIN_VERSION = []() noexcept {
	SKSE::PluginVersionData data;
	data.PluginName("Magnus");
	data.PluginVersion({ magnus::version::kMajor, magnus::version::kMinor, magnus::version::kPatch });
	data.UsesAddressLibrary();
	data.UsesNoStructs();
	return data;
}();

SKSE_PLUGIN_QUERY(const SKSE::QueryInterface*, SKSE::PluginInfo* info)
{
	info->infoVersion = SKSE::PluginInfo::kVersion;
	info->name = SKSEPlugin_Version.pluginName;
	info->version = SKSEPlugin_Version.pluginVersion;
	return true;
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* skse)
{
	static const auto settings = ReadSettings();
	OpenLog(settings.verboseLog);
	SKSE::Init(skse, { .log = false });
	magnus::log::info("Magnus {}", magnus::version::kText);
	if (REL::Module::IsVR()) {
		magnus::log::error("Skyrim VR is not supported");
		return false;
	}
	return magnus::hooks::Install(settings);
}
