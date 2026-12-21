#pragma once

#include "pch.h"
#include "Version.h"
#include "StateLogic.h"

namespace HandScaleDrawFix
{
	// Version number comes from project(... VERSION x.y.z) in CMakeLists.txt.
	inline constexpr int		 kVersionMajor	= HANDSCALEDRAWFIX_VERSION_MAJOR;
	inline constexpr int		 kVersionMinor	= HANDSCALEDRAWFIX_VERSION_MINOR;
	inline constexpr int		 kVersionPatch	= HANDSCALEDRAWFIX_VERSION_PATCH;
	inline constexpr const char* kVersionString = HANDSCALEDRAWFIX_VERSION_STRING;

	class Config
	{
	public:
		static Config& GetSingleton()
		{
			static Config singleton;
			return singleton;
		}

		void Load()
		{
			// Resolve the ini next to the game executable; MO2's virtual file
			// system maps Data/SKSE/Plugins to the winning mod folder.
			wchar_t exeBuf[32768]{};
			const DWORD exeLen = GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
			std::filesystem::path exeDir;
			if (exeLen > 0 && exeLen < std::size(exeBuf)) {
				exeDir = std::filesystem::path(std::wstring(exeBuf, exeLen)).parent_path();
			} else {
				SKSE::log::warn("GetModuleFileNameW failed (len={}, err={}); config path may be wrong", exeLen, GetLastError());
			}

			iniPathW = (exeDir / L"Data" / L"SKSE" / L"Plugins" / L"HandScaleDrawFix.ini").wstring();
			iniPath = WideToUtf8(iniPathW);

			std::error_code ec;
			if (!std::filesystem::exists(iniPathW, ec)) {
				SKSE::log::warn("config file not found: {} (using built-in defaults)", iniPath);
			}

			const wchar_t* p = iniPathW.c_str();

			enabled = GetPrivateProfileIntW(L"General", L"bEnabled", 1, p) != 0;
			firstPerson = GetPrivateProfileIntW(L"General", L"bFirstPerson", 1, p) != 0;
			thirdPerson = GetPrivateProfileIntW(L"General", L"bThirdPerson", 1, p) != 0;
			restoreOnSheathe = GetPrivateProfileIntW(L"General", L"bRestoreOnSheathe", 1, p) != 0;
			diagnosticOnly = GetPrivateProfileIntW(L"General", L"bDiagnosticOnly", 0, p) != 0;

			wchar_t buf[64]{};
			GetPrivateProfileStringW(L"General", L"fHandScale", L"1.0", buf, static_cast<DWORD>(std::size(buf)), p);
			float parsed = static_cast<float>(std::wcstod(buf, nullptr));
			const float clamped = StateLogic::ClampTargetScale(parsed);
			if (clamped != parsed) {
				SKSE::log::warn("fHandScale '{}' is invalid or out of range; using {:.3f}", WideToUtf8(buf), clamped);
			}
			targetScale = clamped;

			SKSE::log::info("config: {} enabled={} target={:.3f} 3p={} 1p={} restoreOnSheathe={} diag={}",
				iniPath, enabled.load(), targetScale.load(), thirdPerson.load(), firstPerson.load(),
				restoreOnSheathe.load(), diagnosticOnly.load());
		}

		std::atomic<bool>  enabled{ true };
		std::atomic<bool>  firstPerson{ true };
		std::atomic<bool>  thirdPerson{ true };
		std::atomic<bool>  restoreOnSheathe{ true };
		std::atomic<bool>  diagnosticOnly{ false };
		std::atomic<float> targetScale{ 1.0f };

		std::wstring iniPathW;
		std::string	 iniPath;

	private:
		Config() = default;

		static std::string WideToUtf8(std::wstring_view a_text)
		{
			if (a_text.empty()) {
				return {};
			}
			const int size = WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0, nullptr, nullptr);
			if (size <= 0) {
				return {};
			}
			std::string out(static_cast<std::size_t>(size), '\0');
			WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), out.data(), size, nullptr, nullptr);
			return out;
		}
	};
}
