#pragma once
// Ljomi Systems house style, shared by every module: fonts, colours, runtime panel text and screen frames.
// Fonts match ljomi-systems.com: Unbounded Light for titles, Hanken Grotesk Medium for everything else (both OFL,
// static instances cut from the Google Fonts variable fonts; licences in res/fonts). Colours are mirrored by
// tools/tracker/panel_model.mjs (CODE) for the panel preview: change both together.
#include "plugin.hpp"

namespace brand {

inline std::shared_ptr<window::Font> displayFont() {
	return APP->window->loadFont(asset::plugin(pluginInstance, "res/fonts/Unbounded-Light.ttf"));
}

inline std::shared_ptr<window::Font> textFont() {
	return APP->window->loadFont(asset::plugin(pluginInstance, "res/fonts/HankenGrotesk-Medium.ttf"));
}

inline float textWidth(NVGcontext* vg, const std::string& s) {
	float b[4];
	return nvgTextBounds(vg, 0, 0, s.c_str(), NULL, b);
}

inline NVGcolor accent() { return nvgRGB(0x9e, 0xe4, 0xaa); } // titles, main readouts
inline NVGcolor dim() { return nvgRGB(0x8b, 0x9d, 0xb3); } // control labels, secondary text
inline NVGcolor bylineColor() { return nvgRGB(0x5f, 0x9a, 0xa6); }
inline NVGcolor screenFill() { return nvgRGB(0x08, 0x0f, 0x1e); }
inline NVGcolor screenEdge() { return nvgRGB(0x24, 0x44, 0x5a); }

// Text centred vertically at a panel position in mm, in whatever font face is current.
inline void label(NVGcontext* vg, float xmm, float ymm, const char* text, float size, NVGcolor col, int align = NVG_ALIGN_CENTER) {
	nvgFontSize(vg, size);
	nvgFillColor(vg, col);
	nvgTextAlign(vg, align | NVG_ALIGN_MIDDLE);
	Vec p = mm2px(Vec(xmm, ymm));
	nvgText(vg, p.x, p.y, text, NULL);
}

// "LJOMI SYSTEMS" under a module title, in the text font.
inline void byline(NVGcontext* vg, float xmm, float ymm, int align = NVG_ALIGN_LEFT) {
	auto font = textFont();
	if (!font)
		return;
	nvgFontFaceId(vg, font->handle);
	nvgTextLetterSpacing(vg, 1.5f);
	label(vg, xmm, ymm, "LJOMI SYSTEMS", 7.f, bylineColor(), align);
	nvgTextLetterSpacing(vg, 0.f);
}

// Title and byline centred across a panel widthMm wide; the title shrinks to fit narrow panels.
inline void header(NVGcontext* vg, const char* title, float widthMm) {
	auto font = displayFont();
	if (!font)
		return;
	nvgFontFaceId(vg, font->handle);
	float size = 13.f;
	nvgFontSize(vg, size);
	const float avail = mm2px(widthMm - 3.f);
	const float w = textWidth(vg, title);
	if (w > avail)
		size *= avail / w;
	label(vg, widthMm / 2, 7.5f, title, size, accent());
	byline(vg, widthMm / 2, 13.6f, NVG_ALIGN_CENTER);
}

// The rounded dark frame behind every code-drawn screen; draw it from Widget::draw().
inline void screen(NVGcontext* vg, Vec size) {
	nvgBeginPath(vg);
	nvgRoundedRect(vg, 0, 0, size.x, size.y, 2.f);
	nvgFillColor(vg, screenFill());
	nvgFill(vg);
	nvgStrokeColor(vg, screenEdge());
	nvgStrokeWidth(vg, 0.7f);
	nvgStroke(vg);
}

} // namespace brand
