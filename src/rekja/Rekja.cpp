#include "plugin.hpp"
#include "common/Brand.hpp"
#include "RekjaSkin.hpp"

// Rekja: Generate CV from an image contour scan
// Panel: design/rekja/Rekja.skin.json (edit it in rack-skin-editor), 38 HP. Its enums, config calls, control
// placement, theme and labels are generated into RekjaSkin.hpp:
//   node tools/gen_skin.mjs design/rekja/Rekja.skin.json
// Enum order is patch-file order. The editor appends new entries and gen_skin refuses to change published ones.

struct Rekja : Module, RekjaSkin {
	Rekja() {
		configure(this);
	}

	void process(const ProcessArgs& args) override {
	}
};

struct RekjaWidget : ModuleWidget {
	RekjaWidget(Rekja* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Rekja.svg")));
		brand::addScrews(this);

		// Panel text from the skin (Rack's SVG renderer ignores <text>).
		RekjaSkinLabels* labels = new RekjaSkinLabels;
		labels->box.size = box.size;
		addChild(labels);

		RekjaSkin::addWidgets(this, module);
	}

	// Each display (code-drawn screen) in the skin is placed through a method named after its class, e.g.
	//   void addScopeDisplay(int index, math::Rect box) { ScopeDisplay* d = new ScopeDisplay; d->box = box; addChild(d); }
	// (draw it with brand::screen() from src/common/Brand.hpp).
};

Model* modelRekja = createModel<Rekja, RekjaWidget>("Rekja");
