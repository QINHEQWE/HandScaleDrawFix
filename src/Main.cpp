#include "pch.h"
#include "Config.h"
#include "Core.h"
#include "Main.h"

namespace HandScaleDrawFix
{
	namespace
	{
		// Only touched from the game main thread (inside the PlayerCharacter::Update hook).
		Core::Reconciler g_reconciler{};

		bool IsWeaponOut(RE::PlayerCharacter* a_player)
		{
			auto* state = a_player->AsActorState();
			if (!state) {
				return false;
			}
			// kSheathed = 0; kWantToDraw / kDrawing / kDrawn / kWantToSheathe / kSheathing = 1..5.
			// Treat everything except fully sheathed as "weapon out", so the correction
			// covers the draw animation, the drawn stance and the sheathe animation.
			return state->GetWeaponState() != RE::WEAPON_STATE::kSheathed;
		}

		struct HandEquip
		{
			bool isSpell{ false };
			bool isTwoHanded{ false };
			bool isEmpty{ false };
		};

		HandEquip GetHandEquip(RE::PlayerCharacter* a_player, bool a_leftHand)
		{
			auto* equipped = a_player->GetEquippedObject(a_leftHand);
			if (!equipped) {
				return HandEquip{ .isEmpty = true };
			}
			if (!equipped->Is(RE::FormType::Spell)) {
				return {};
			}
			auto* spell = static_cast<RE::SpellItem*>(equipped);
			return HandEquip{ .isSpell = true, .isTwoHanded = spell->IsTwoHanded() };
		}

		// Magic-only loadouts are blacklisted: forcing 1.0 is only needed for weapon
		// clipping. A weapon/shield in one hand and magic in the other still
		// enforces both hands so the two hands never end up at different sizes.
		bool IsDualMagicLoadout(RE::PlayerCharacter* a_player)
		{
			const auto left = GetHandEquip(a_player, true);
			const auto right = GetHandEquip(a_player, false);
			const bool spellIsTwoHanded = (left.isSpell && left.isTwoHanded) || (right.isSpell && right.isTwoHanded);
			return StateLogic::IsDualMagic(left.isSpell, right.isSpell, left.isEmpty, right.isEmpty, spellIsTwoHanded);
		}

		void LogEvent(const Core::Event& a_event)
		{
			const char* tree = Core::kTreeNames[a_event.tree];
			const char* node = Core::kNodeNames[a_event.node];

			switch (a_event.kind) {
			case Core::EventKind::RootChanged:
				SKSE::log::info("{} 3D root changed; hand state reset", tree);
				break;
			case Core::EventKind::NodeChanged:
				SKSE::log::info("{} ({}): node identity changed; hand state reset", node, tree);
				break;
			case Core::EventKind::WeaponOutEntered:
				SKSE::log::info("weapon out ({} tree): enforcing hand scale {:.3f}", tree, a_event.a);
				break;
			case Core::EventKind::NodeMissing:
				SKSE::log::warn("hand node not found: {} ({} tree) - skipped; the skeleton must provide NPC L/R Hand nodes", node, tree);
				break;
			case Core::EventKind::BaselineFromDraw:
				SKSE::log::info("{} ({}): no sheathed sample yet; using hand scale {:.4f} seen on draw as the restore value", node, tree, a_event.a);
				break;
			case Core::EventKind::EpisodeSummary:
				SKSE::log::info("{} ({}): corrected hand scale {} time(s) while the weapon was out", node, tree, a_event.count);
				break;
			case Core::EventKind::NoSheathedBaseline:
				SKSE::log::info("{} ({}): no sheathed baseline; leaving hand scale at {:.4f}", node, tree, a_event.a);
				break;
			case Core::EventKind::RestoreOwned:
				SKSE::log::info("{} ({}): restored sheathed hand scale {:.4f} -> {:.4f}", node, tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::RestoreSkipped:
				SKSE::log::info("{} ({}): restore skipped; node holds {:.4f}, ours was {:.4f}", node, tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::DiagEntry:
				SKSE::log::info("[DIAG] {} ({}): hand scale {:.4f} on draw (target {:.4f})", node, tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::DiagMismatch:
				SKSE::log::info("[DIAG] {} ({}): hand scale {:.4f} would be reset to {:.4f}", node, tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::HandWrite:
				SKSE::log::info("{} ({}): hand scale {:.4f} -> {:.4f} while weapon is out", node, tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::DualMagicSuppressed:
				SKSE::log::info("dual-wield magic readied ({} tree): hand scale left untouched", tree);
				break;
			case Core::EventKind::AttachNormalize:
				SKSE::log::info("attach node {} ({}): counter-scale {:.4f} -> {:.4f}", Core::kAttachNames[a_event.node], tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::AttachRestoreOwned:
				SKSE::log::info("attach node {} ({}): restored counter-scale {:.4f} -> {:.4f}", Core::kAttachNames[a_event.node], tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::AttachDiagMismatch:
				SKSE::log::info("[DIAG] attach node {} ({}): counter-scale {:.4f} would be reset to {:.4f}", Core::kAttachNames[a_event.node], tree, a_event.a, a_event.b);
				break;
			case Core::EventKind::AttachNodesMissing:
				SKSE::log::warn("{} tree: WEAPON/PreWEAPON/SHIELD/PreSHIELD nodes not found; weapon counter-scale normalization skipped", tree);
				break;
			}
		}

		void Poll(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::GetSingleton();

			Core::FrameConfig frameConfig{};
			frameConfig.diagnosticOnly = cfg.diagnosticOnly.load();

			const bool weaponOut = IsWeaponOut(a_player);
			const bool dualMagic = weaponOut && IsDualMagicLoadout(a_player);

			Core::FrameSample sample{};
			sample.active = weaponOut && !dualMagic;
			sample.suppressed = dualMagic;
			for (int t = 0; t < Core::kTreeCount; ++t) {
				auto* root = a_player->Get3D(t == Core::kFirstPerson);
				if (!root) {
					continue;
				}
				sample.trees[t].root = root;
				for (int n = 0; n < Core::kNodeCount; ++n) {
					auto* node = root->GetObjectByName(RE::BSFixedString(Core::kNodeNames[n]));
					if (node) {
						sample.trees[t].nodes[n] = Core::NodeSample{ .node = node, .scale = node->local.scale };
					}
				}
				for (int n = 0; n < Core::kAttachCount; ++n) {
					auto* node = root->GetObjectByName(RE::BSFixedString(Core::kAttachNames[n]));
					if (node) {
						sample.trees[t].attach[n] = Core::NodeSample{ .node = node, .scale = node->local.scale };
					}
				}
			}

			static std::vector<Core::Write> s_writes;
			static std::vector<Core::Event> s_events;
			s_writes.clear();
			s_events.clear();
			g_reconciler.Step(frameConfig, sample, s_writes, s_events);

			for (const auto& write : s_writes) {
				static_cast<RE::NiAVObject*>(const_cast<void*>(write.node))->local.scale = write.value;
			}
			for (const auto& event : s_events) {
				LogEvent(event);
			}
		}

		struct PlayerUpdateHook
		{
			static void thunk(RE::PlayerCharacter* a_self, float a_delta)
			{
				// Original Update first (animation / skeleton update), then our write,
				// so the enforced scale is the frame's final value.
				func(a_self, a_delta);
				if (!Config::GetSingleton().enabled.load()) {
					return;
				}
				Poll(a_self);
			}

			static inline REL::Relocation<decltype(thunk)> func{};

			static void Install()
			{
				// PlayerCharacter's vtable shares the Actor prefix; Actor::Update is
				// slot 0x0AD. Hooking the player's own vtable catches the player.
				REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
				func = vtbl.write_vfunc(0x0AD, thunk);
				SKSE::log::info("hooked PlayerCharacter::Update vfunc 0xAD");
			}
		};
	}

	void Install()
	{
		g_reconciler.Reset();
		PlayerUpdateHook::Install();
		const auto& cfg = Config::GetSingleton();
		SKSE::log::info("HandScaleDrawFix {} installed (enabled={} diag={})",
			kVersionString, cfg.enabled.load(), cfg.diagnosticOnly.load());
	}
}
