#pragma once

// SKSE-free decisions used by the hand scale state machine, so host-side tests
// can cover the boundaries without the game runtime.
#include <algorithm>
#include <cmath>

namespace HandScaleDrawFix::StateLogic
{
	inline constexpr float kMinTargetScale = 0.05f;
	inline constexpr float kMaxTargetScale = 5.0f;

	inline bool NearlyEqual(float a_lhs, float a_rhs, float a_epsilon) noexcept
	{
		return std::abs(a_lhs - a_rhs) <= a_epsilon;
	}

	// A baseline must be a real, positive scale. A NaN or non-positive sample
	// must never become a restore target.
	inline bool IsUsableScale(float a_value) noexcept
	{
		return std::isfinite(a_value) && a_value > 0.0f;
	}

	inline bool ShouldWriteScale(float a_current, float a_target, float a_epsilon) noexcept
	{
		return !NearlyEqual(a_current, a_target, a_epsilon);
	}

	// Only undo a value that is still the one we wrote. If an animation or
	// another plugin replaced it with a third value, leave that value alone.
	inline bool CanRestoreOwnedValue(bool a_wrote, float a_current, float a_lastWritten, float a_epsilon) noexcept
	{
		return a_wrote && NearlyEqual(a_current, a_lastWritten, a_epsilon);
	}

	// Non-finite or non-positive ini values fall back to 1.0.
	inline float ClampTargetScale(float a_value) noexcept
	{
		if (!std::isfinite(a_value) || a_value <= 0.0f) {
			return 1.0f;
		}
		return std::clamp(a_value, kMinTargetScale, kMaxTargetScale);
	}
}
