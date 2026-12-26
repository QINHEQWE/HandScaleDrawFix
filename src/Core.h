#pragma once

// SKSE-free hand scale state machine.
// Main.cpp feeds one frame of sampled skeleton state after PlayerCharacter::Update
// and applies the returned writes; host tests drive the same class with a mock tree.
#include "StateLogic.h"

#include <cstdint>
#include <vector>

namespace HandScaleDrawFix::Core
{
	inline constexpr float kEpsilon = 0.0005f;
	inline constexpr float kTargetScale = 1.0f;
	inline constexpr int   kTreeCount = 2;
	inline constexpr int   kNodeCount = 2;
	inline constexpr int   kThirdPerson = 0;
	inline constexpr int   kFirstPerson = 1;

	inline constexpr const char* kTreeNames[kTreeCount]{ "3P", "1P" };
	inline constexpr const char* kNodeNames[kNodeCount]{ "NPC L Hand [LHnd]", "NPC R Hand [RHnd]" };

	enum class EventKind
	{
		RootChanged,
		NodeChanged,
		WeaponOutEntered,
		NodeMissing,
		BaselineFromDraw,
		EpisodeSummary,
		NoSheathedBaseline,
		RestoreOwned,
		RestoreSkipped,
		DiagEntry,
		DiagMismatch,
		HandWrite,
		DualMagicSuppressed
	};

	struct Event
	{
		EventKind	  kind;
		int			  tree{ 0 };
		int			  node{ 0 };
		float		  a{ 0.0f };
		float		  b{ 0.0f };
		std::uint32_t count{ 0 };
	};

	struct FrameConfig
	{
		bool diagnosticOnly{ false };
	};

	// node == nullptr means the node is missing this frame. node is an opaque
	// identity handle for the same frame; the caller owns the actual object.
	struct NodeSample
	{
		const void* node{ nullptr };
		float		scale{ 1.0f };
	};

	struct TreeSample
	{
		const void* root{ nullptr };
		NodeSample	nodes[kNodeCount];
	};

	struct FrameSample
	{
		// Enforce mode: a weapon is out and the loadout is not dual-wield magic.
		bool	   active{ false };
		// Dual-wield magic while the weapon state is drawn: pause enforcement and
		// keep the sheathed baseline frozen (magic frames are not sheathed frames).
		bool	   suppressed{ false };
		TreeSample trees[kTreeCount];
	};

	struct Write
	{
		const void* node{ nullptr };
		float		value{ 1.0f };
	};

	class Reconciler
	{
	public:
		void Reset()
		{
			for (auto& t : trees_) {
				t = TreeState{};
			}
		}

		void Step(const FrameConfig& a_cfg, const FrameSample& a_sample,
			std::vector<Write>& a_writes, std::vector<Event>& a_events)
		{
			for (int treeIndex = 0; treeIndex < kTreeCount; ++treeIndex) {
				StepTree(treeIndex, a_cfg, a_sample.active, a_sample.suppressed, a_sample.trees[treeIndex], a_writes, a_events);
			}
		}

	private:
		struct HandNodeState
		{
			const void*	  node{ nullptr };
			float		  baselineScale{ 1.0f };	 // value restored on sheathe
			float		  lastWritten{ 1.0f };		 // last value this plugin wrote
			bool		  hasBaseline{ false };
			bool		  wrote{ false };			 // we wrote during the current draw episode
			bool		  warnedMissing{ false };
			bool		  diagLogged{ false };
			bool		  diagEntryLogged{ false };
			bool		  loggedThisEpisode{ false };
			std::uint32_t episodeWrites{ 0 };		 // frames we had to correct while drawn
		};

		struct TreeState
		{
			const void* root{ nullptr };
			bool		wasActive{ false };
			bool		wasSuppressed{ false };
			HandNodeState nodes[kNodeCount];
		};

		static void Emit(std::vector<Event>& a_events, EventKind a_kind, int a_tree, int a_node = 0,
			float a_a = 0.0f, float a_b = 0.0f, std::uint32_t a_count = 0)
		{
			a_events.push_back(Event{ .kind = a_kind, .tree = a_tree, .node = a_node, .a = a_a, .b = a_b, .count = a_count });
		}

		void StepTree(int a_treeIndex, const FrameConfig& a_cfg, bool a_active, bool a_suppressed, const TreeSample& a_sample,
			std::vector<Write>& a_writes, std::vector<Event>& a_events)
		{
			auto& tree = trees_[a_treeIndex];

			if (!a_sample.root) {
				if (tree.root) {
					tree = TreeState{};
				}
				return;
			}
			if (tree.root != a_sample.root) {
				// 3D rebuild (load, equipment change, view switch): old baselines
				// and node state belong to the previous tree.
				if (tree.root) {
					Emit(a_events, EventKind::RootChanged, a_treeIndex);
				}
				tree = TreeState{};
				tree.root = a_sample.root;
			}

			const bool entering = a_active && !tree.wasActive;
			const bool suppressedEntering = a_suppressed && !tree.wasSuppressed;
			tree.wasActive = a_active;
			tree.wasSuppressed = a_suppressed;
			if (entering) {
				Emit(a_events, EventKind::WeaponOutEntered, a_treeIndex, 0, kTargetScale);
			}
			if (suppressedEntering) {
				Emit(a_events, EventKind::DualMagicSuppressed, a_treeIndex);
			}

			for (int nodeIndex = 0; nodeIndex < kNodeCount; ++nodeIndex) {
				auto&		ns = tree.nodes[nodeIndex];
				const auto& sampleNode = a_sample.nodes[nodeIndex];
				if (!sampleNode.node) {
					if (!ns.warnedMissing) {
						ns.warnedMissing = true;
						Emit(a_events, EventKind::NodeMissing, a_treeIndex, nodeIndex);
					}
					continue;
				}

				if (ns.node != sampleNode.node) {
					// Same root address can still be rebuilt. A new node identity
					// invalidates the old baseline and ownership.
					const bool hadNode = ns.node != nullptr;
					const bool warned = ns.warnedMissing;
					ns = HandNodeState{};
					ns.node = sampleNode.node;
					ns.warnedMissing = warned;
					if (hadNode) {
						Emit(a_events, EventKind::NodeChanged, a_treeIndex, nodeIndex);
					}
				}

				float current = sampleNode.scale;

				if (a_active && !ns.hasBaseline && StateLogic::IsUsableScale(current)) {
					// No sheathed frame has been sampled for this node yet: the save
					// was loaded with the weapon out, or the 3D tree / node was
					// rebuilt while drawn. The first value seen before the plugin
					// touches the node is the best estimate of its untouched scale.
					ns.baselineScale = current;
					ns.hasBaseline = true;
					Emit(a_events, EventKind::BaselineFromDraw, a_treeIndex, nodeIndex, current);
				}

				if (a_active && a_cfg.diagnosticOnly && !ns.diagEntryLogged) {
					ns.diagEntryLogged = true;
					Emit(a_events, EventKind::DiagEntry, a_treeIndex, nodeIndex, current, kTargetScale);
				}

				if (!a_active) {
					// Restore on the first sheathed frame where the node is visible.
					// This also covers a node that was missing on the exact transition frame.
					if (ns.wrote) {
						if (ns.episodeWrites > 0) {
							Emit(a_events, EventKind::EpisodeSummary, a_treeIndex, nodeIndex, 0.0f, 0.0f, ns.episodeWrites);
						}
						if (!ns.hasBaseline) {
							Emit(a_events, EventKind::NoSheathedBaseline, a_treeIndex, nodeIndex, current);
						} else if (StateLogic::CanRestoreOwnedValue(ns.wrote, current, ns.lastWritten, kEpsilon)) {
							a_writes.push_back(Write{ .node = sampleNode.node, .value = ns.baselineScale });
							Emit(a_events, EventKind::RestoreOwned, a_treeIndex, nodeIndex, current, ns.baselineScale);
							current = ns.baselineScale;
						} else {
							Emit(a_events, EventKind::RestoreSkipped, a_treeIndex, nodeIndex, current, ns.lastWritten);
						}
						ns.episodeWrites = 0;
						ns.loggedThisEpisode = false;
					}

					ns.wrote = false;
					ns.diagLogged = false;
					ns.diagEntryLogged = false;
					// Sample every sheathed frame so the next draw restores the value
					// the game / RaceMenu / other hand-size mods actually use when sheathed.
					// Dual-wield magic frames are not sheathed: keep the last real sheathed baseline.
					if (!a_suppressed && StateLogic::IsUsableScale(current)) {
						ns.baselineScale = current;
						ns.hasBaseline = true;
					}
					continue;
				}

				if (!StateLogic::ShouldWriteScale(current, kTargetScale, kEpsilon)) {
					continue;
				}

				if (a_cfg.diagnosticOnly) {
					if (!ns.diagLogged) {
						ns.diagLogged = true;
						Emit(a_events, EventKind::DiagMismatch, a_treeIndex, nodeIndex, current, kTargetScale);
					}
					continue;
				}

				// Called after the original PlayerCharacter::Update so this is the last
				// write of the frame; animations that key the hand bone scale are
				// overwritten again on the next frame.
				a_writes.push_back(Write{ .node = sampleNode.node, .value = kTargetScale });
				ns.wrote = true;
				ns.lastWritten = kTargetScale;
				if (!ns.loggedThisEpisode) {
					ns.loggedThisEpisode = true;
					Emit(a_events, EventKind::HandWrite, a_treeIndex, nodeIndex, current, kTargetScale);
				}
				++ns.episodeWrites;
			}
		}

		TreeState trees_[kTreeCount]{};
	};
}
