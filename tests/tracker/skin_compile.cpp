// Compile-only check (-fsyntax-only, see tests/run.sh): the generated TrackerSkin.hpp builds against the Rack SDK,
// including addWidgets() and the label widget, which Tracker.cpp doesn't use yet.
#include "plugin.hpp"
#include "tracker/TrackerSkin.hpp"

struct SkinTestWidget : ModuleWidget {
	void addLaneDisplay(int, math::Rect) {}
	void addTransportDisplay(int, math::Rect) {}
};
template void TrackerSkin::addWidgets<SkinTestWidget>(SkinTestWidget*, Module*);

struct SkinTestModule : Module, TrackerSkin {
	SkinTestModule() { configure(this); }
};
static_assert(TrackerSkin::SameInterface<SkinTestModule>::ok, "");

static TrackerSkinLabels* makeLabels() { return new TrackerSkinLabels; }
