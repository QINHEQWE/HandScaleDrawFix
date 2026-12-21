#include "pch.h"
#include "Config.h"
#include "Main.h"

using namespace std::literals;

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);

	auto& cfg = HandScaleDrawFix::Config::GetSingleton();
	cfg.Load();

	SKSE::log::info("HandScaleDrawFix {} loaded (weapon-drawn hand bone scale correction)", HandScaleDrawFix::kVersionString);

	const auto messaging = SKSE::GetMessagingInterface();
	if (!messaging) {
		SKSE::log::critical("messaging interface unavailable");
		return false;
	}

	if (!messaging->RegisterListener(
			[](SKSE::MessagingInterface::Message* a_msg) {
				if (a_msg->type != SKSE::MessagingInterface::kDataLoaded) {
					return;
				}

				// Install once: write_vfunc on an already patched slot would point
				// func at our own thunk and recurse forever.
				static std::atomic_bool s_installed{ false };
				if (s_installed.exchange(true)) {
					SKSE::log::warn("kDataLoaded received again, install skipped");
					return;
				}

				SKSE::log::info("runtime {} / installing hooks", REL::Module::get().version().string("."));
				HandScaleDrawFix::Install();
			})) {
		SKSE::log::error("failed to register messaging listener - plugin stays loaded but hooks not installed");
	}

	return true;
}

// SKSE 2.0.20 (1.5.97) only reads SKSEPlugin_Query + SKSEPlugin_Load;
// 2.2.8 / 2.3.1 read SKSEPlugin_Version. SKSEPluginInfo emits the compatible
// pair so one DLL covers both runtimes (same pattern as LegSeatFix).
SKSEPluginInfo(
	.Version = REL::Version{ HandScaleDrawFix::kVersionMajor, HandScaleDrawFix::kVersionMinor, HandScaleDrawFix::kVersionPatch, 0 },
	.Name = "HandScaleDrawFix"sv,
	.Author = "QINHEQWE"sv,
	.SupportEmail = ""sv,
	.StructCompatibility = SKSE::StructCompatibility::Independent,
	.RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary,
	.MinimumSKSEVersion = REL::Version{ 2, 0, 0 }
)
