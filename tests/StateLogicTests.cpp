#include "Core.h"
#include "StateLogic.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace Core = HandScaleDrawFix::Core;

namespace
{
	int g_failures = 0;
	int g_checks = 0;

	void Check(bool a_ok, const std::string& a_what)
	{
		++g_checks;
		if (!a_ok) {
			std::cerr << "FAIL: " << a_what << '\n';
			++g_failures;
		}
	}

	bool Near(float a_value, float a_expected, float a_eps = 0.0006f)
	{
		return std::abs(a_value - a_expected) <= a_eps;
	}

	using Core::EventKind;

	struct MockNode
	{
		const void* ptr{ nullptr };
		bool		present{ true };
		float		scale{ 1.0f };
	};

	struct MockTree
	{
		const void* root{ nullptr };
		bool		present{ false };
		MockNode	nodes[2];
	};

	class MockWorld
	{
	public:
		Core::Reconciler rec{};
		Core::FrameConfig cfg{};
		bool			  active{ false };
		MockTree		  trees[2]{};
		std::vector<Core::Write> writes{};
		std::vector<Core::Event> events{};

		const void* NewId()
		{
			return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(nextId_++));
		}

		MockTree& BuildTree(int a_tree, float a_scale)
		{
			auto& t = trees[a_tree];
			t.present = true;
			t.root = NewId();
			for (auto& n : t.nodes) {
				n.ptr = NewId();
				n.present = true;
				n.scale = a_scale;
			}
			return t;
		}

		void RemoveTree(int a_tree)
		{
			trees[a_tree] = MockTree{};
		}

		MockNode* Find(const void* a_ptr)
		{
			for (auto& t : trees) {
				if (!t.present) {
					continue;
				}
				for (auto& n : t.nodes) {
					if (n.present && n.ptr == a_ptr) {
						return &n;
					}
				}
			}
			return nullptr;
		}

		void Step()
		{
			Core::FrameSample sample{};
			sample.active = active;
			for (int t = 0; t < Core::kTreeCount; ++t) {
				if (!cfg.treeEnabled[t] || !trees[t].present) {
					continue;
				}
				sample.trees[t].root = trees[t].root;
				for (int n = 0; n < Core::kNodeCount; ++n) {
					if (trees[t].nodes[n].present) {
						sample.trees[t].nodes[n] = Core::NodeSample{ .node = trees[t].nodes[n].ptr, .scale = trees[t].nodes[n].scale };
					}
				}
			}

			writes.clear();
			events.clear();
			rec.Step(cfg, sample, writes, events);
			for (const auto& w : writes) {
				auto* node = Find(w.node);
				Check(node != nullptr, "write must target a present node");
				if (node) {
					node->scale = w.value;
				}
			}
		}

		int Count(EventKind a_kind) const
		{
			int count = 0;
			for (const auto& e : events) {
				if (e.kind == a_kind) {
					++count;
				}
			}
			return count;
		}

		int Count(EventKind a_kind, int a_tree, int a_node) const
		{
			int count = 0;
			for (const auto& e : events) {
				if (e.kind == a_kind && e.tree == a_tree && e.node == a_node) {
					++count;
				}
			}
			return count;
		}

		const Core::Event* Find(EventKind a_kind, int a_tree, int a_node) const
		{
			for (const auto& e : events) {
				if (e.kind == a_kind && e.tree == a_tree && e.node == a_node) {
					return &e;
				}
			}
			return nullptr;
		}

	private:
		std::uintptr_t nextId_{ 0x10000 };
	};

	// ---- scenario tests ----

	void TestBasicDrawnRestoresSheathedValue()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		for (int i = 0; i < 3; ++i) {
			w.Step();
			Check(w.writes.empty() && w.events.empty(), "sheathed idle: no writes and no events");
		}

		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f) && Near(w.trees[0].nodes[1].scale, 1.0f), "draw frame enforces 1.0");
		Check(w.Count(EventKind::WeaponOutEntered) == 1, "draw emits one WeaponOutEntered");
		Check(w.Count(EventKind::HandWrite) == 2, "draw logs one HandWrite per hand");
		Check(w.writes.size() == 2, "draw writes both hands once");

		w.Step();
		Check(w.writes.empty() && w.events.empty(), "steady drawn frame does not write again");

		// Drawn-state animation keeps overwriting the hand bones every frame.
		for (int i = 0; i < 5; ++i) {
			w.trees[0].nodes[0].scale = 0.83f;
			w.trees[0].nodes[1].scale = 0.83f;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 1.0f) && Near(w.trees[0].nodes[1].scale, 1.0f), "drawn animation rewrite is corrected each frame");
			Check(w.writes.size() == 2, "each corrected frame writes both hands");
			Check(w.Count(EventKind::HandWrite) == 0, "repeated corrections do not re-log HandWrite");
		}

		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f) && Near(w.trees[0].nodes[1].scale, 0.83f), "sheathe restores 0.83");
		Check(w.writes.size() == 2, "sheathe restores both hands");
		Check(w.Count(EventKind::RestoreOwned) == 2, "sheathe logs RestoreOwned per hand");
		const auto* summary = w.Find(EventKind::EpisodeSummary, 0, 0);
		Check(summary && summary->count == 6, "episode summary counts 6 corrected frames");

		w.Step();
		Check(w.writes.empty() && w.events.empty(), "sheathed again: no writes or events");
	}

	void TestRestoreDisabled()
	{
		MockWorld w;
		w.cfg.restoreOnSheathe = false;
		w.BuildTree(0, 0.83f);
		w.Step();

		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "restore-disabled: drawn enforces 1.0");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "restore-disabled: sheathe leaves 1.0 in place");
		Check(w.writes.empty(), "restore-disabled: no restore write");
		Check(w.Count(EventKind::RestoreOwned) == 0, "restore-disabled: no RestoreOwned event");
		Check(w.Count(EventKind::EpisodeSummary) == 2, "restore-disabled: summary still logged");

		// The sheathed baseline is now 1.0, so the next draw needs no write.
		w.Step();
		w.active = true;
		w.Step();
		Check(w.writes.empty(), "restore-disabled: later draw with 1.0 baseline needs no write");
		w.active = false;
		w.Step();
		Check(w.writes.empty() && Near(w.trees[0].nodes[0].scale, 1.0f), "restore-disabled: later sheathe writes nothing");
	}

	void TestRestoreDisabledWithIdleReset()
	{
		MockWorld w;
		w.cfg.restoreOnSheathe = false;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		w.active = false;
		// The idle animation resets the bones on its own before our post-Update step.
		w.trees[0].nodes[0].scale = 0.83f;
		w.trees[0].nodes[1].scale = 0.83f;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "restore-disabled: idle animation value is not fought");
		Check(w.writes.empty(), "restore-disabled: no write on sheathe frame");
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "restore-disabled: resamples the new 0.83 baseline next draw");
	}

	void TestThirdValueOnSheatheIsNotOverwritten()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "third-value: draw writes 1.0");

		w.active = false;
		w.trees[0].nodes[0].scale = 0.70f;
		w.trees[0].nodes[1].scale = 0.70f;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.70f) && Near(w.trees[0].nodes[1].scale, 0.70f), "third-value: external value is left untouched");
		Check(w.writes.empty(), "third-value: no restore write");
		Check(w.Count(EventKind::RestoreSkipped) == 2, "third-value: restore skipped logged once per hand");

		// The new sheathed baseline is the external value.
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "third-value: next draw enforces 1.0");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.70f), "third-value: next sheathe restores the new 0.70 baseline");
	}

	void TestDrawnAtLoadWithoutSheathedBaseline()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "load-drawn: enforces 1.0 without a sheathed sample");
		Check(w.Count(EventKind::WeaponOutEntered) == 1, "load-drawn: entering logged");
		Check(w.Count(EventKind::BaselineFromDraw) == 2, "load-drawn: value seen on draw becomes the restore baseline");
		const auto* drawnBaseline = w.Find(EventKind::BaselineFromDraw, 0, 0);
		Check(drawnBaseline && Near(drawnBaseline->a, 0.83f), "load-drawn: baseline carries the pre-correction value");

		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f) && Near(w.trees[0].nodes[1].scale, 0.83f), "load-drawn: sheathe restores the value seen on draw");
		Check(w.Count(EventKind::RestoreOwned) == 2, "load-drawn: restore logged");
		Check(w.Count(EventKind::NoSheathedBaseline) == 0, "load-drawn: no missing-baseline warning");

		// Sheathed sampling now takes over from the restored value.
		w.Step();
		w.trees[0].nodes[0].scale = 0.70f;
		w.trees[0].nodes[1].scale = 0.70f;
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "load-drawn: later draw works");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.70f), "load-drawn: later sheathe restores the sheathed value");
	}

	void TestBaselineFromDrawGuards()
	{
		// Node missing from the start, appears mid-draw: its own value becomes the baseline.
		{
			MockWorld w;
			w.BuildTree(0, 0.83f);
			w.trees[0].nodes[0].present = false;
			w.Step();
			w.active = true;
			w.Step();
			w.trees[0].nodes[0].present = true;
			w.trees[0].nodes[0].scale = 0.70f;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 1.0f), "draw-baseline: late node is enforced");
			Check(w.Count(EventKind::BaselineFromDraw, 0, 0) == 1, "draw-baseline: late node captures its value once");
			const auto* captured = w.Find(EventKind::BaselineFromDraw, 0, 0);
			Check(captured && Near(captured->a, 0.70f), "draw-baseline: late node carries its pre-correction value");
			w.active = false;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 0.70f), "draw-baseline: late node restores its captured value");
		}

		// First seen value already at target: that value is kept as the baseline when
		// a later drawn-state animation perturbs the bone.
		{
			MockWorld w;
			w.BuildTree(0, 1.0f);
			w.active = true;
			w.Step();
			Check(w.writes.empty(), "draw-baseline: target value at draw needs no write");
			Check(w.Count(EventKind::BaselineFromDraw) == 2, "draw-baseline: target value is still captured");
			w.trees[0].nodes[0].scale = 0.5f;
			w.trees[0].nodes[1].scale = 0.5f;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 1.0f), "draw-baseline: later perturbation corrected");
			w.active = false;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 1.0f), "draw-baseline: sheathe restores the captured 1.0");
			Check(w.Count(EventKind::RestoreOwned) == 2, "draw-baseline: restore of captured 1.0 logged");
		}

		// An unusable value (NaN) seen on draw must not become a restore target.
		{
			MockWorld w;
			w.BuildTree(0, std::nanf(""));
			w.active = true;
			w.Step();
			Check(w.Count(EventKind::BaselineFromDraw) == 0, "draw-baseline: NaN is not captured");
			Check(Near(w.trees[0].nodes[0].scale, 1.0f), "draw-baseline: NaN is corrected to the target");
			w.active = false;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 1.0f), "draw-baseline: nothing to restore without a usable baseline");
			Check(w.Count(EventKind::NoSheathedBaseline) == 2, "draw-baseline: unusable baseline reported");
		}

		// An unusable sheathed sample must not overwrite a previously sampled baseline.
		{
			MockWorld w;
			w.BuildTree(0, 0.83f);
			w.Step();
			w.trees[0].nodes[0].scale = std::nanf("");
			w.trees[0].nodes[1].scale = std::nanf("");
			w.Step();
			w.trees[0].nodes[0].scale = 0.83f;
			w.trees[0].nodes[1].scale = 0.83f;
			w.Step();
			w.active = true;
			w.Step();
			w.active = false;
			w.Step();
			Check(Near(w.trees[0].nodes[0].scale, 0.83f), "draw-baseline: NaN sheathed sample does not poison the baseline");
			Check(w.Count(EventKind::NoSheathedBaseline) == 0, "draw-baseline: earlier baseline survives a NaN sample");
		}
	}

	void TestRootRebuildMidDraw()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "rebuild: first draw enforces 1.0");

		w.BuildTree(0, 0.90f);
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f) && Near(w.trees[0].nodes[1].scale, 1.0f), "rebuild: new tree enforced immediately");
		Check(w.Count(EventKind::RootChanged) == 1, "rebuild: RootChanged logged");
		Check(w.Count(EventKind::WeaponOutEntered) == 1, "rebuild: entering logged again for the new tree");
		Check(w.Count(EventKind::NodeChanged) == 0, "rebuild: no spurious NodeChanged");
		Check(w.Count(EventKind::BaselineFromDraw) == 2, "rebuild: baseline captured from the rebuilt tree's own value");
		const auto* rebuiltBaseline = w.Find(EventKind::BaselineFromDraw, 0, 1);
		Check(rebuiltBaseline && Near(rebuiltBaseline->a, 0.90f), "rebuild: captured baseline carries the 0.90 value");

		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.90f) && Near(w.trees[0].nodes[1].scale, 0.90f), "rebuild: new tree restores the value it was built with, not the old baseline");
		Check(w.Count(EventKind::NoSheathedBaseline) == 0, "rebuild: new tree has its own restore baseline");
		Check(w.writes.size() == 2 && w.Count(EventKind::RestoreOwned) == 2, "rebuild: new tree restores its captured baseline");

		w.Step();	// samples 0.90
		w.trees[0].nodes[0].scale = 0.83f;
		w.trees[0].nodes[1].scale = 0.83f;
		w.Step();	// samples 0.83
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "rebuild: later draw enforces 1.0");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "rebuild: later sheathe restores new baseline");
	}

	void TestNodeIdentityChangeSameRoot()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "node-change: draw writes 1.0");

		// Same root, new node object for the left hand, value back at skeleton default.
		w.trees[0].nodes[0].ptr = w.NewId();
		w.trees[0].nodes[0].scale = 0.83f;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "node-change: new node enforced");
		Check(w.Count(EventKind::NodeChanged, 0, 0) == 1, "node-change: NodeChanged logged for the left hand only");
		Check(w.Count(EventKind::BaselineFromDraw, 0, 0) == 1, "node-change: recreated node's own value becomes its baseline");

		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "node-change: recreated node restores the value it was rebuilt with");
		Check(Near(w.trees[0].nodes[1].scale, 0.83f), "node-change: untouched right hand restores its old baseline");
		Check(w.Count(EventKind::NoSheathedBaseline) == 0, "node-change: recreated node has a restore baseline");
		Check(w.Count(EventKind::RestoreOwned, 0, 0) == 1, "node-change: recreated node restores normally");
		Check(w.Count(EventKind::RestoreOwned, 0, 1) == 1, "node-change: right hand restores normally");
	}

	void TestNodeMissingThenReappears()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();

		w.active = false;
		w.trees[0].nodes[0].present = false;
		w.Step();
		Check(w.Count(EventKind::NodeMissing, 0, 0) == 1, "missing: NodeMissing warned once");
		Check(Near(w.trees[0].nodes[1].scale, 0.83f), "missing: visible right hand still restores");

		// The missing node comes back on a later sheathed frame: its restore must not be lost.
		w.trees[0].nodes[0].present = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "missing: restore happens on the first frame the node is visible again");
		Check(w.Count(EventKind::RestoreOwned, 0, 0) == 1, "missing: deferred restore logged");
		Check(w.Count(EventKind::NodeMissing, 0, 0) == 0, "missing: no duplicate warning while still missing");
	}

	void TestMissingWarningLifetime()
	{
		MockWorld w;
		w.BuildTree(0, 0.83f);
		w.trees[0].nodes[1].present = false;
		w.active = true;
		w.Step();
		Check(w.Count(EventKind::NodeMissing, 0, 1) == 1, "missing-lifetime: first warning");
		w.Step();
		Check(w.Count(EventKind::NodeMissing, 0, 1) == 0, "missing-lifetime: warning not repeated every frame");
		w.BuildTree(0, 0.83f);
		w.trees[0].nodes[1].present = false;
		w.Step();
		Check(w.Count(EventKind::NodeMissing, 0, 1) == 1, "missing-lifetime: new 3D root warns again");
	}

	void TestDiagnosticOnly()
	{
		MockWorld w;
		w.cfg.diagnosticOnly = true;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		Check(w.writes.empty(), "diag: never writes");
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "diag: leaves scale untouched");
		Check(w.Count(EventKind::DiagEntry) == 2, "diag: entry value logged per hand");
		Check(w.Count(EventKind::DiagMismatch) == 2, "diag: mismatch logged per hand");
		const auto* mismatch = w.Find(EventKind::DiagMismatch, 0, 0);
		Check(mismatch && Near(mismatch->a, 0.83f) && Near(mismatch->b, 1.0f), "diag: mismatch carries current and target");

		for (int i = 0; i < 3; ++i) {
			w.trees[0].nodes[0].scale = 0.40f;
			w.Step();
			Check(w.Count(EventKind::DiagMismatch) == 0, "diag: mismatch not re-logged within the episode");
			Check(w.writes.empty(), "diag: still no writes");
		}

		w.active = false;
		w.Step();
		Check(w.writes.empty(), "diag: no writes on sheathe");
		w.trees[0].nodes[0].scale = 0.83f;
		w.trees[0].nodes[1].scale = 0.83f;
		w.Step();
		w.active = true;
		w.Step();
		Check(w.Count(EventKind::DiagEntry) == 2, "diag: next episode logs entry again");
		Check(w.Count(EventKind::DiagMismatch) == 2, "diag: next episode logs mismatch again");

		// No mismatch: entry is still logged, mismatch is not.
		w.active = false;
		w.Step();
		w.trees[0].nodes[0].scale = 1.0f;
		w.trees[0].nodes[1].scale = 1.0f;
		w.Step();
		w.active = true;
		w.Step();
		Check(w.Count(EventKind::DiagEntry) == 2, "diag: entry logged even when value already matches");
		Check(w.Count(EventKind::DiagMismatch) == 0, "diag: matching value has no mismatch");
	}

	void TestDiagnosticNodeAppearsMidDraw()
	{
		MockWorld w;
		w.cfg.diagnosticOnly = true;
		w.BuildTree(0, 0.83f);
		w.trees[0].nodes[0].present = false;
		w.Step();
		w.active = true;
		w.Step();
		Check(w.Count(EventKind::DiagEntry, 0, 0) == 0, "diag-late: missing node has no entry yet");
		Check(w.Count(EventKind::DiagEntry, 0, 1) == 1, "diag-late: present node logs entry");
		Check(w.Count(EventKind::DiagMismatch, 0, 1) == 1, "diag-late: present node logs mismatch");

		w.trees[0].nodes[0].present = true;
		w.Step();
		Check(w.Count(EventKind::DiagEntry, 0, 0) == 1, "diag-late: node appearing mid-draw logs entry once");
		Check(w.Count(EventKind::DiagMismatch, 0, 0) == 1, "diag-late: node appearing mid-draw logs mismatch once");
		w.Step();
		Check(w.Count(EventKind::DiagEntry, 0, 0) == 0, "diag-late: entry is not repeated");
	}

	void TestTreeDisabledAndIndependent()
	{
		MockWorld w;
		w.cfg.treeEnabled[1] = false;
		w.BuildTree(0, 0.83f);
		w.BuildTree(1, 0.90f);
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.0f), "disabled-tree: enabled 3P enforced");
		Check(Near(w.trees[1].nodes[0].scale, 0.90f), "disabled-tree: disabled 1P untouched");
		Check(w.writes.size() == 2, "disabled-tree: only 3P writes");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "disabled-tree: 3P restores");
		Check(Near(w.trees[1].nodes[0].scale, 0.90f), "disabled-tree: 1P still untouched");

		// Both enabled, independent baselines and lifetimes.
		MockWorld v;
		v.BuildTree(0, 0.83f);
		v.BuildTree(1, 0.90f);
		v.Step();
		v.active = true;
		v.Step();
		Check(Near(v.trees[0].nodes[0].scale, 1.0f) && Near(v.trees[1].nodes[0].scale, 1.0f), "trees: both enforced");
		Check(v.Count(EventKind::WeaponOutEntered) == 2, "trees: entering logged for both trees");

		// 1P tree disappears mid-draw (view switch / unload), then a new one appears.
		v.RemoveTree(1);
		v.Step();
		Check(Near(v.trees[0].nodes[0].scale, 1.0f), "trees: 3P unaffected by 1P removal");
		v.BuildTree(1, 0.85f);
		v.Step();
		Check(Near(v.trees[1].nodes[0].scale, 1.0f), "trees: recreated 1P tree enforced");
		Check(v.Count(EventKind::WeaponOutEntered, 1, 0) == 1, "trees: recreated tree logs entering again");

		v.active = false;
		v.Step();
		Check(Near(v.trees[0].nodes[0].scale, 0.83f), "trees: 3P restores its own baseline");
		Check(Near(v.trees[1].nodes[0].scale, 0.85f), "trees: recreated 1P tree restores the value it was built with");
	}

	void TestCustomTargetAndTolerance()
	{
		MockWorld w;
		w.cfg.targetScale = 1.25f;
		w.BuildTree(0, 0.83f);
		w.Step();
		w.active = true;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 1.25f), "custom-target: enforces 1.25");
		const auto* write = w.Find(EventKind::HandWrite, 0, 0);
		Check(write && Near(write->a, 0.83f) && Near(write->b, 1.25f), "custom-target: HandWrite carries from/to");
		w.active = false;
		w.Step();
		Check(Near(w.trees[0].nodes[0].scale, 0.83f), "custom-target: restores 0.83");

		// Within tolerance: no write.
		MockWorld v;
		v.BuildTree(0, 1.0002f);
		v.Step();
		v.active = true;
		v.Step();
		Check(v.writes.empty(), "tolerance: 1.0002 vs 1.0 needs no write");
		v.active = false;
		v.Step();
		Check(v.writes.empty(), "tolerance: nothing to restore");

		// Target equal to baseline, animation perturbs during drawn state.
		MockWorld u;
		u.cfg.targetScale = 0.83f;
		u.BuildTree(0, 0.83f);
		u.Step();
		u.active = true;
		u.Step();
		Check(u.writes.empty(), "target==baseline: no write needed at draw");
		u.trees[0].nodes[0].scale = 1.0f;
		u.trees[0].nodes[1].scale = 1.0f;
		u.Step();
		Check(Near(u.trees[0].nodes[0].scale, 0.83f), "target==baseline: animation perturbation corrected");
		u.active = false;
		u.Step();
		Check(Near(u.trees[0].nodes[0].scale, 0.83f), "target==baseline: sheathe leaves 0.83");
	}

	void TestStateLogicPure()
	{
		using namespace HandScaleDrawFix::StateLogic;
		constexpr float eps = 0.0005f;

		Check(ShouldWriteScale(0.852f, 1.0f, eps), "logic: 0.852 needs correction");
		Check(!ShouldWriteScale(1.0f, 1.0f, eps), "logic: exact target needs no write");
		Check(!ShouldWriteScale(1.0002f, 1.0f, eps), "logic: noise ignored");
		Check(ShouldWriteScale(1.001f, 1.0f, eps), "logic: outside tolerance corrected");

		Check(CanRestoreOwnedValue(true, 1.0f, 1.0f, eps), "logic: owned value restorable");
		Check(CanRestoreOwnedValue(true, 1.0002f, 1.0f, eps), "logic: owned with noise restorable");
		Check(!CanRestoreOwnedValue(false, 1.0f, 1.0f, eps), "logic: never-written not restored");
		Check(!CanRestoreOwnedValue(true, 0.852f, 1.0f, eps), "logic: third value not overwritten");

		Check(ClampTargetScale(1.0f) == 1.0f, "logic: target 1.0");
		Check(ClampTargetScale(0.0f) == 1.0f, "logic: zero falls back to 1.0");
		Check(ClampTargetScale(-2.0f) == 1.0f, "logic: negative falls back to 1.0");
		Check(ClampTargetScale(std::nanf("")) == 1.0f, "logic: NaN falls back to 1.0");
		Check(ClampTargetScale(INFINITY) == 1.0f, "logic: infinity falls back to 1.0");
		Check(ClampTargetScale(100.0f) == kMaxTargetScale, "logic: clamps high");
		Check(ClampTargetScale(0.001f) == kMinTargetScale, "logic: clamps low");

		Check(IsUsableScale(1.0f), "logic: 1.0 is usable");
		Check(IsUsableScale(0.0001f), "logic: small positive scale is usable");
		Check(!IsUsableScale(0.0f), "logic: zero is not usable");
		Check(!IsUsableScale(-0.5f), "logic: negative is not usable");
		Check(!IsUsableScale(std::nanf("")), "logic: NaN is not usable");
		Check(!IsUsableScale(INFINITY), "logic: infinity is not usable");
	}

	// ---- randomized stress test ----

	void RunFuzz(std::uint32_t a_seed, int a_frames, const Core::FrameConfig& a_cfg)
	{
		MockWorld w;
		w.cfg = a_cfg;
		std::mt19937 rng(a_seed);
		auto chance = [&](double p) { return std::bernoulli_distribution(p)(rng); };
		auto randf = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };

		const float noiseValues[] = { 0.5f, 0.70f, 0.83f, 0.90f, 1.0f, 1.13f, 1.25f };

		w.BuildTree(0, randf(0.80f, 1.05f));
		w.BuildTree(1, randf(0.80f, 1.05f));

		struct TreeMirror
		{
			const void* root{ nullptr };
			const void* node[2]{};
			bool		baselineValid[2]{};
			float		baseline[2]{};
			bool		episodeValid[2]{};
			bool		episodeWrote[2]{};
			float		episodeBaseline[2]{};
			bool		pendingSheathe[2]{};
		} mirror[2]{};

		bool prevActive = false;
		int	 activeFrames = 0;
		int	 maxActiveRun = 0;

		for (int frame = 0; frame < a_frames; ++frame) {
			// --- random world mutations ---
			if (w.active) {
				if (chance(0.015)) {
					w.active = false;
				}
			} else if (chance(0.03)) {
				w.active = true;
			}

			if (w.trees[0].present && chance(0.002)) {
				w.BuildTree(0, randf(0.80f, 1.05f));
			}
			if (w.trees[1].present) {
				if (chance(0.004)) {
					w.RemoveTree(1);
				} else if (chance(0.002)) {
					w.BuildTree(1, randf(0.80f, 1.05f));
				}
			} else if (chance(0.02)) {
				w.BuildTree(1, randf(0.80f, 1.05f));
			}

			for (int t = 0; t < Core::kTreeCount; ++t) {
				if (!w.trees[t].present) {
					continue;
				}
				for (int n = 0; n < Core::kNodeCount; ++n) {
					auto& node = w.trees[t].nodes[n];
					if (node.present) {
						if (chance(0.0006)) {
							node.present = false;
						}
					} else if (chance(0.03)) {
						node.present = true;
						if (chance(0.5)) {
							node.ptr = w.NewId();
						}
					}
				}
			}

			// Animation / external writers run inside the original Update, before our step.
			if (w.active) {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.trees[t].present) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						if (w.trees[t].nodes[n].present && chance(0.35)) {
							w.trees[t].nodes[n].scale = noiseValues[rng() % std::size(noiseValues)];
						}
					}
				}
			} else {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.trees[t].present) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						if (w.trees[t].nodes[n].present && chance(0.02)) {
							w.trees[t].nodes[n].scale = noiseValues[rng() % std::size(noiseValues)];
						}
					}
				}
			}

			// Snapshot pre-step values.
			float pre[2][2]{};
			bool  prePresent[2][2]{};
			for (int t = 0; t < Core::kTreeCount; ++t) {
				for (int n = 0; n < Core::kNodeCount; ++n) {
					prePresent[t][n] = w.trees[t].present && w.trees[t].nodes[n].present;
					if (prePresent[t][n]) {
						pre[t][n] = w.trees[t].nodes[n].scale;
					}
				}
			}

			w.Step();

			// --- update mirrors for identity changes that happened this frame ---
			for (int t = 0; t < Core::kTreeCount; ++t) {
				if (!w.cfg.treeEnabled[t]) {
					continue;
				}
				auto& m = mirror[t];
				if (!w.trees[t].present) {
					m = TreeMirror{};
					continue;
				}
				if (m.root != w.trees[t].root) {
					m = TreeMirror{};
					m.root = w.trees[t].root;
				}
				for (int n = 0; n < Core::kNodeCount; ++n) {
					const void* ptr = w.trees[t].nodes[n].present ? w.trees[t].nodes[n].ptr : nullptr;
					if (ptr && m.node[n] != ptr) {
						// New node identity: old baseline, ownership and episode bookkeeping are invalid.
						m.node[n] = ptr;
						m.baselineValid[n] = false;
						m.episodeValid[n] = false;
						m.episodeWrote[n] = false;
						m.pendingSheathe[n] = false;
					}
				}
			}

			// No sheathed baseline yet: the core captures the pre-step value of a
			// present node on its first active frame as the restore baseline.
			if (w.active) {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.cfg.treeEnabled[t] || !w.trees[t].present) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						if (prePresent[t][n] && !mirror[t].baselineValid[n]) {
							mirror[t].baseline[n] = pre[t][n];
							mirror[t].baselineValid[n] = true;
							mirror[t].episodeBaseline[n] = pre[t][n];
							mirror[t].episodeValid[n] = true;
						}
					}
				}
			}

			// Active episode entry: freeze the baseline captured while sheathed.
			const bool entered = w.active && !prevActive;
			const bool left = !w.active && prevActive;
			if (entered) {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.cfg.treeEnabled[t]) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						mirror[t].episodeValid[n] = mirror[t].baselineValid[n];
						mirror[t].episodeWrote[n] = false;
						mirror[t].episodeBaseline[n] = mirror[t].baseline[n];
						mirror[t].pendingSheathe[n] = false;
					}
				}
				activeFrames = 0;
			}
			if (left) {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.cfg.treeEnabled[t]) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						mirror[t].pendingSheathe[n] = mirror[t].episodeValid[n] && mirror[t].episodeWrote[n] &&
							w.cfg.restoreOnSheathe && !w.cfg.diagnosticOnly;
					}
				}
			}

			// --- invariants ---
			if (w.cfg.diagnosticOnly) {
				Check(w.writes.empty(), "fuzz: diagnostic only never writes");
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.trees[t].present || !w.cfg.treeEnabled[t]) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						if (prePresent[t][n]) {
							Check(Near(w.trees[t].nodes[n].scale, pre[t][n]), "fuzz: diagnostic leaves values untouched");
						}
					}
				}
			} else {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.cfg.treeEnabled[t] || !w.trees[t].present) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						const bool present = w.trees[t].nodes[n].present;
						if (!present) {
							continue;
						}
						const float post = w.trees[t].nodes[n].scale;
						if (w.active) {
							Check(Near(post, w.cfg.targetScale), "fuzz: active frame ends at target");
							if (!Near(pre[t][n], w.cfg.targetScale)) {
								mirror[t].episodeWrote[n] = true;
							}
						} else {
							if (!w.cfg.restoreOnSheathe) {
								Check(Near(post, pre[t][n]), "fuzz: restore disabled leaves sheathed value alone");
							} else if (mirror[t].pendingSheathe[n]) {
								if (Near(pre[t][n], w.cfg.targetScale)) {
									Check(Near(post, mirror[t].episodeBaseline[n]), "fuzz: pending restore writes frozen baseline");
								} else {
									Check(Near(post, pre[t][n]), "fuzz: owned restore skipped when node holds external value");
								}
								mirror[t].pendingSheathe[n] = false;
							} else {
								Check(Near(post, pre[t][n]), "fuzz: inactive frame leaves the value unless a restore was pending");
							}
						}
					}
				}
			}

			// Event-stream sanity.
			int handWriteEvents = 0;
			for (const auto& e : w.events) {
				if (!w.cfg.treeEnabled[e.tree]) {
					Check(false, "fuzz: event for a disabled tree");
				}
				if (e.kind == EventKind::HandWrite) {
					++handWriteEvents;
					Check(Near(e.b, w.cfg.targetScale), "fuzz: HandWrite target matches config");
					Check(!Near(e.a, e.b), "fuzz: HandWrite only logged for a real mismatch");
				}
			}
			Check(handWriteEvents <= 4, "fuzz: at most one HandWrite per tree/node per frame");
			if (w.cfg.diagnosticOnly) {
				Check(handWriteEvents == 0, "fuzz: no HandWrite in diagnostic mode");
			}

			// --- update baseline mirror from post-step values while sheathed ---
			if (!w.active) {
				for (int t = 0; t < Core::kTreeCount; ++t) {
					if (!w.cfg.treeEnabled[t] || !w.trees[t].present) {
						continue;
					}
					for (int n = 0; n < Core::kNodeCount; ++n) {
						if (w.trees[t].nodes[n].present) {
							mirror[t].baseline[n] = w.trees[t].nodes[n].scale;
							mirror[t].baselineValid[n] = true;
						}
					}
				}
			} else {
				++activeFrames;
				if (activeFrames > maxActiveRun) {
					maxActiveRun = activeFrames;
				}
			}

			prevActive = w.active;
		}
		(void)maxActiveRun;
	}

	void RunAllFuzz()
	{
		Core::FrameConfig base{};
		RunFuzz(0x51F1D001u, 12000, base);

		Core::FrameConfig noRestore = base;
		noRestore.restoreOnSheathe = false;
		RunFuzz(0x51F1D002u, 12000, noRestore);

		Core::FrameConfig custom = base;
		custom.targetScale = 1.25f;
		RunFuzz(0x51F1D003u, 12000, custom);

		Core::FrameConfig diag = base;
		diag.diagnosticOnly = true;
		RunFuzz(0x51F1D004u, 12000, diag);

		Core::FrameConfig thirdOnly = base;
		thirdOnly.treeEnabled[1] = false;
		RunFuzz(0x51F1D005u, 12000, thirdOnly);

		Core::FrameConfig lowerTarget = base;
		lowerTarget.targetScale = 0.90f;
		lowerTarget.treeEnabled[0] = false;
		RunFuzz(0x51F1D006u, 12000, lowerTarget);
	}
}

int main()
{
	TestStateLogicPure();
	TestBasicDrawnRestoresSheathedValue();
	TestRestoreDisabled();
	TestRestoreDisabledWithIdleReset();
	TestThirdValueOnSheatheIsNotOverwritten();
	TestDrawnAtLoadWithoutSheathedBaseline();
	TestBaselineFromDrawGuards();
	TestRootRebuildMidDraw();
	TestNodeIdentityChangeSameRoot();
	TestNodeMissingThenReappears();
	TestMissingWarningLifetime();
	TestDiagnosticOnly();
	TestDiagnosticNodeAppearsMidDraw();
	TestTreeDisabledAndIndependent();
	TestCustomTargetAndTolerance();
	RunAllFuzz();

	if (g_failures != 0) {
		std::cerr << g_failures << " failure(s) out of " << g_checks << " check(s)\n";
		return 1;
	}
	std::cout << "all " << g_checks << " checks passed\n";
	return 0;
}
