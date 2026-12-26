#pragma once

// SKSE-free decisions used by the hand scale state machine, so host-side tests
// can cover the boundaries without the game runtime.
#include <cmath>

namespace HandScaleDrawFix::StateLogic
{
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

	// Magic-only blacklist: both hands hold spells, one hand holds a spell while
	// the other hand is empty, or a two-handed (master-level) spell occupies the
	// hands. A spell paired with a weapon/shield is deliberately not excluded, so
	// both hands stay symmetric at the target scale.
	inline bool IsDualMagic(bool a_leftIsSpell, bool a_rightIsSpell, bool a_leftEmpty, bool a_rightEmpty, bool a_spellIsTwoHanded) noexcept
	{
		if (a_leftIsSpell && (a_rightIsSpell || a_rightEmpty)) {
			return true;
		}
		if (a_rightIsSpell && a_leftEmpty) {
			return true;
		}
		return (a_leftIsSpell || a_rightIsSpell) && a_spellIsTwoHanded;
	}
}
