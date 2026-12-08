// Mac-style controls for Tracker (hand-written; Tracker is not skin-generated). The jacks and knobs come from
// common/CustomComponents.hpp; these are the parts that set has no equivalent for.
#pragma once
#include "plugin.hpp"
#include "common/CustomComponents.hpp"

namespace trackercomponents {

// Light window size: the dark window in McLightBezel.svg (7.9 of 12 units at 6.1 mm).
static const float LIGHT_MM = 4.0f;
static const float LIGHT_RADIUS_MM = 0.8f;

// A light drawn as a rounded square to fill the bezel window. Unlit it shows a dim tint of its colour, so a
// column of effect buttons still reads as that effect.
template <typename TBase>
struct SquareLight : TBase {
	SquareLight() {
		this->box.size = mm2px(math::Vec(LIGHT_MM, LIGHT_MM));
		NVGcolor dark = nvgRGB(0x2b, 0x2e, 0x33);
		this->bgColor = this->baseColors.empty() ? dark : color::lerp(dark, this->baseColors[0], 0.22f);
		this->borderColor = nvgRGBA(0, 0, 0, 0x50);
	}
	void shape(NVGcontext* vg) {
		nvgBeginPath(vg);
		nvgRoundedRect(vg, 0, 0, this->box.size.x, this->box.size.y, mm2px(LIGHT_RADIUS_MM));
	}
	void drawBackground(const widget::Widget::DrawArgs& args) override {
		shape(args.vg);
		nvgFillColor(args.vg, this->bgColor);
		nvgFill(args.vg);
		nvgStrokeColor(args.vg, this->borderColor);
		nvgStrokeWidth(args.vg, 0.5f);
		nvgStroke(args.vg);
	}
	void drawLight(const widget::Widget::DrawArgs& args) override {
		if (this->color.a <= 0.f)
			return;
		shape(args.vg);
		nvgFillColor(args.vg, this->color);
		nvgFill(args.vg);
	}
};

struct Bezel : app::SvgSwitch {
	Bezel() {
		momentary = true;
		addFrame(Svg::load(asset::plugin(pluginInstance, "res/components/McLightBezel.svg")));
		shadow->opacity = 0.f;
	}
};

// Momentary light button (the light is driven by the module).
template <typename TLight>
struct LightButton : rack::componentlibrary::LightButton<Bezel, SquareLight<TLight>> {};

// Toggle: each press flips the param; the light shows it.
template <typename TLight>
struct LightLatch : LightButton<TLight> {
	LightLatch() {
		this->momentary = false;
	}
};

// MacButtonSmall for a button whose state the module owns: momentary, and its red "on" cap shows while the given
// light is lit (or while held). PLAY uses it: a press toggles the transport, the cap shows that it is playing.
struct MacButtonSmallLit : MacButtonSmall {
	int lightId = -1;
	MacButtonSmallLit() {
		momentary = true;
	}
	void step() override {
		engine::ParamQuantity* pq = getParamQuantity();
		bool on = pq && pq->getValue() > 0.5f;
		if (pq && pq->module && lightId >= 0 && pq->module->lights[lightId].getBrightness() > 0.5f)
			on = true;
		std::shared_ptr<window::Svg> frame = frames[on ? 1 : 0];
		if (sw->svg != frame) {
			sw->setSvg(frame);
			fb->setDirty();
		}
		MacButtonSmall::step();
	}
};

struct Trimpot : app::SvgKnob {
	Trimpot() {
		minAngle = -0.75f * M_PI;
		maxAngle = 0.75f * M_PI;
		setSvg(Svg::load(asset::plugin(pluginInstance, "res/components/McTrimpot.svg")));
		fb->addChildBelow(customcomponents::layer("res/components/McTrimpot_bg.svg", box.size), tw);
		shadow->opacity = 0.f;
	}
};

} // namespace trackercomponents
