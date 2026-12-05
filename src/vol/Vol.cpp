#include "plugin.hpp"
#include "common/Brand.hpp"
#include "VolSkin.hpp"

// Vol: CV routing to samples
// Panel: design/vol/Vol.skin.json (edit it in rack-skin-editor), 42 HP. Its enums, config calls, control
// placement, theme and labels are generated into VolSkin.hpp:
//   node tools/gen_skin.mjs design/vol/Vol.skin.json
// Enum order is patch-file order. The editor appends new entries and gen_skin refuses to change published ones.

struct Vol : Module, VolSkin {
	Vol() {
		configure(this);
	}

	void process(const ProcessArgs& args) override {
	}
};

// One of the six screens down the left of the panel (skin class Display1Widget). Frame only for now.
struct Display1Widget : Widget {
	int index = 0;

	void draw(const DrawArgs& args) override {
		brand::screen(args.vg, box.size);
	}
};

struct VolWidget : ModuleWidget {
	VolWidget(Vol* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Vol.svg")));

		// Panel text from the skin (Rack's SVG renderer ignores <text>).
		VolSkinLabels* labels = new VolSkinLabels;
		labels->box.size = box.size;
		addChild(labels);

		VolSkin::addWidgets(this, module);
	}

	// Each display (code-drawn screen) in the skin is placed through a method named after its class.
	void addDisplay1Widget(int index, math::Rect box) {
		Display1Widget* d = new Display1Widget;
		d->index = index;
		d->box = box;
		addChild(d);
	}
};

Model* modelVol = createModel<Vol, VolWidget>("Vol");
