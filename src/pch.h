#pragma once

// windows.h must come first; NOMINMAX keeps min/max macros out of std::min/std::max
#ifndef NOMINMAX
#	define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#	define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <SKSE/Impl/PCH.h>

#include <SKSE/SKSE.h>

#include <RE/A/Actor.h>
#include <RE/A/ActorState.h>
#include <RE/N/NiAVObject.h>
#include <RE/N/NiTransform.h>
#include <RE/P/PlayerCharacter.h>
#include <RE/T/TESObjectREFR.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
