// Rekja engine tests (no Rack): image -> edges -> polylines -> crossings -> CV voices. Run: sh tests/run.sh
// Extra images: tests/out/rekja_test photo.jpg [more.png ...]
// Writes per image to tests/out/: scan_<name>.png (top: image + polylines, bottom: voice channels over one scan)
// and scan_<name>_mono.wav (skyline, unquantised glide) / scan_<name>_poly.wav (8 voices, quantised to C major).
#include "rekja/ScanEngine.hpp"
#include "rekja/ImageDecode.hpp"
#include "stb_image_write.h"
#include <chrono>
#include <cstdio>
#include <string>

using namespace scan;

static int failures = 0;
#define CHECK(cond)                                                          \
	do {                                                                     \
		if (!(cond)) {                                                       \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
			failures++;                                                      \
		}                                                                    \
	} while (0)

static const int SR = 48000;
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static void writeWav(const std::string& path, const std::vector<float>& m) {
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f) return;
	auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
	auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
	uint32_t bytes = (uint32_t) m.size() * 2;
	std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
	u32(16); u16(1); u16(1); u32(SR); u32(SR * 2); u16(2); u16(16);
	std::fwrite("data", 1, 4, f); u32(bytes);
	for (float v : m) {
		int16_t q = (int16_t) std::lround(std::max(-1.f, std::min(1.f, v)) * 32767.f);
		std::fwrite(&q, 2, 1, f);
	}
	std::fclose(f);
}

// --- tiny RGB canvas ------------------------------------------------------------------------------------------
struct Canvas {
	int w, h;
	std::vector<uint8_t> px;
	Canvas(int w, int h) : w(w), h(h), px((size_t) w * h * 3, 0) {}
	void set(int x, int y, const uint8_t* c, float a = 1.f) {
		if (x < 0 || y < 0 || x >= w || y >= h) return;
		uint8_t* p = &px[((size_t) y * w + x) * 3];
		for (int i = 0; i < 3; i++) p[i] = (uint8_t) (p[i] + (c[i] - p[i]) * a);
	}
	void line(float x0, float y0, float x1, float y1, const uint8_t* c) {
		int n = (int) std::ceil(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
		for (int i = 0; i <= n; i++) {
			float t = (float) i / n;
			set((int) (x0 + (x1 - x0) * t), (int) (y0 + (y1 - y0) * t), c);
		}
	}
};
static void hue(int i, uint8_t* c) {
	float hh = std::fmod(i * 0.61803f, 1.f) * 6.f, f = hh - std::floor(hh);
	float rgb[6][3] = {{1, f, 0}, {1 - f, 1, 0}, {0, 1, f}, {0, 1 - f, 1}, {f, 0, 1}, {1, 0, 1 - f}};
	for (int k = 0; k < 3; k++) c[k] = (uint8_t) (60 + 195 * rgb[(int) hh % 6][k]);
}

// --- synthetic skyline -----------------------------------------------------------------------------------------
static std::vector<uint8_t> makeSkyline(int w, int h) {
	std::vector<uint8_t> img((size_t) w * h * 3);
	uint32_t rng = 7;
	auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.f; };
	std::vector<float> lum((size_t) w * h);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			float sky = 0.75f - 0.35f * y / h;
			float hill = h * (0.55f + 0.08f * std::sin(x * 0.012f) + 0.04f * std::sin(x * 0.031f + 1.f));
			lum[(size_t) y * w + x] = y > hill ? 0.45f : sky;
		}
	int x = 10;
	while (x < w - 20) {
		int bw = 25 + (int) (rnd() * 60), top = (int) (h * (0.15f + 0.5f * rnd()));
		float shade = 0.08f + 0.25f * rnd();
		bool spire = rnd() < 0.3f, stepped = rnd() < 0.35f;
		for (int yy = std::max(0, top - (spire ? 40 : 0)); yy < h; yy++)
			for (int xx = x; xx < std::min(w, x + bw); xx++) {
				int rel = xx - x;
				if (spire && yy < top && std::abs(rel - bw / 2) > (yy - (top - 40)) * bw / 80) continue;
				if (stepped && yy < top + 20 && (rel < bw / 4 || rel > bw * 3 / 4)) continue;
				float v = shade;
				if (yy > top + 25 && (rel % 9) > 4 && ((yy - top) % 14) > 8) v += 0.2f; // windows
				lum[(size_t) yy * w + xx] = v;
			}
		x += bw + (int) (rnd() * 15);
	}
	for (size_t i = 0; i < lum.size(); i++) {
		float v = lum[i] + (rnd() - 0.5f) * 0.03f;
		uint8_t q = (uint8_t) std::max(0.f, std::min(255.f, v * 255.f));
		img[i * 3] = img[i * 3 + 1] = img[i * 3 + 2] = q;
	}
	return img;
}

// --- one image through the whole pipeline -----------------------------------------------------------------------
struct Result {
	Scene scene;
	double msGray, msScene, nsPerEval;
	float avgCross, maxCross;
};

static Result run(const std::string& name, const uint8_t* px, int w, int h, int ch, const SceneParams& sp, float scanSec) {
	Result r;
	double t0 = now();
	Gray g = toGray(px, w, h, ch, 640);
	double t1 = now();
	r.scene = buildScene(g, sp);
	double t2 = now();
	r.msGray = (t1 - t0) * 1e3;
	r.msScene = (t2 - t1) * 1e3;
	const Scene& sc = r.scene;

	// Crossing statistics and the cost of one audio-thread evaluation (crossings + voice update).
	Crossing cr[16];
	Voices bench;
	double sum = 0;
	int mx = 0;
	const int N = 1000000;
	double b0 = now();
	for (int i = 0; i < N; i++) {
		int n = sc.crossings((i % 48000) / 48000.f, cr, 16);
		bench.update(cr, n);
		sum += n;
		mx = std::max(mx, n);
	}
	r.nsPerEval = (now() - b0) * 1e9 / N;
	r.avgCross = (float) (sum / N);
	r.maxCross = (float) mx;

	// Picture: image + polylines on top, voice channels (pitch = height) below.
	Canvas cv(g.w, g.h * 2 + 4);
	for (int y = 0; y < g.h; y++)
		for (int x = 0; x < g.w; x++) {
			uint8_t v = (uint8_t) (g.at(x, y) * 255.f * 0.4f);
			uint8_t c[3] = {v, v, v};
			cv.set(x, y, c);
		}
	for (size_t li = 0; li < sc.lines.size(); li++) {
		uint8_t c[3];
		hue((int) li, c);
		const auto& p = sc.lines[li].pts;
		for (size_t i = 1; i < p.size(); i++)
			cv.line(p[i - 1].x * g.w, p[i - 1].y * g.h, p[i].x * g.w, p[i].y * g.h, c);
	}
	Voices vp;
	int oy = g.h + 4;
	for (int x = 0; x < g.w; x++) {
		for (int s = 0; s < 4; s++) { // several updates per pixel column, like the audio thread would
			int n = sc.crossings((x + s / 4.f) / g.w, cr, 16);
			vp.update(cr, n);
		}
		for (int ch = 0; ch < vp.channels; ch++) {
			if (!vp.gate[ch]) continue;
			uint8_t c[3];
			hue(ch * 3 + 1, c);
			cv.set(x, oy + (int) (vp.y[ch] * g.h), c);
			cv.set(x, oy + (int) (vp.y[ch] * g.h) + 1, c);
		}
		int n = sc.crossings((x + 0.5f) / g.w, cr, 16);
		if (n) {
			uint8_t wht[3] = {255, 255, 255};
			cv.set(x, oy + (int) (cr[0].y * g.h) - 2, wht, 0.6f); // mono skyline, just above
		}
	}
	stbi_write_png(("tests/out/rekja_" + name + ".png").c_str(), cv.w, cv.h, 3, cv.px.data(), cv.w * 3);

	// Audio: one scan of scanSec seconds.
	int frames = (int) (scanSec * SR);
	std::vector<float> mono(frames), poly(frames);
	Voices v;
	float phM = 0.f, envM = 0.f, glideV = 0.f;
	float ph[16] = {}, env[16] = {}, dec[16] = {};
	for (int i = 0; i < frames; i++) {
		float x = (float) i / frames;
		int n = sc.crossings(x, cr, 16);
		// mono skyline: continuous pitch, 2 octaves from C3
		if (n) glideV = pitchOf(cr[0].y, 2.f, -1.f);
		envM += ((n ? 1.f : 0.f) - envM) * 0.002f;
		phM += 261.63f * std::pow(2.f, glideV) / SR;
		phM -= std::floor(phM);
		mono[i] = 0.3f * envM * std::sin(2 * 3.14159265f * phM);
		// poly: 8 voices, quantised, plucked on trigger, thickness -> level
		v.update(cr, n);
		float out = 0.f;
		for (int ch = 0; ch < v.channels; ch++) {
			if (v.trig[ch]) { env[ch] = 1.f; dec[ch] = 1.f; }
			float target = v.gate[ch] ? 0.25f : 0.f;
			dec[ch] *= 0.99985f;
			env[ch] += (std::max(target, dec[ch] * (v.gate[ch] ? 1.f : 0.f)) - env[ch]) * 0.003f;
			float hz = 261.63f * std::pow(2.f, quantize(pitchOf(v.y[ch], 3.f, -1.f), 0xAB5));
			ph[ch] += hz / SR;
			ph[ch] -= std::floor(ph[ch]);
			float tri = 4.f * std::fabs(ph[ch] - 0.5f) - 1.f;
			out += env[ch] * (0.4f + 0.6f * v.thickness[ch]) * tri;
		}
		poly[i] = 0.12f * out;
	}
	writeWav("tests/out/rekja_" + name + "_mono.wav", mono);
	writeWav("tests/out/rekja_" + name + "_poly.wav", poly);

	std::printf("%-14s %4dx%-4d lines %4zu  segs %5zu  crossings avg %.1f max %.0f  | gray %.1f ms  scene %.1f ms  eval %.0f ns\n",
	            name.c_str(), g.w, g.h, sc.lines.size(), sc.segs.size(), r.avgCross, r.maxCross, r.msGray, r.msScene, r.nsPerEval);
	return r;
}

// --- checks -----------------------------------------------------------------------------------------------------
static void testQuantize() {
	CHECK(std::fabs(quantize(1.f / 12.f, 0xAB5) - 0.f) < 1e-6f || std::fabs(quantize(1.f / 12.f, 0xAB5) - 2.f / 12.f) < 1e-6f);
	CHECK(std::fabs(quantize(5.9f / 12.f, 0xAB5) - 5.f / 12.f) < 1e-6f);
	CHECK(std::fabs(quantize(-0.4f / 12.f, 0xAB5)) < 1e-6f);
	CHECK(std::fabs(quantize(1.f + 10.6f / 12.f, 0xAB5) - (1.f + 11.f / 12.f)) < 1e-6f);
}

static void testSynthetic() {
	// White horizontal bar 40 px tall on black: two edges -> two crossings, a near-vertical side never crosses.
	int w = 200, h = 100;
	std::vector<uint8_t> px((size_t) w * h, 0);
	for (int y = 30; y < 70; y++)
		for (int x = 40; x < 160; x++) px[(size_t) y * w + x] = 255;
	Scene sc = buildScene(toGray(px.data(), w, h, 1, 640), SceneParams());
	Crossing cr[16];
	int n = sc.crossings(0.5f, cr, 16);
	CHECK(n == 2);
	if (n == 2) {
		CHECK(std::fabs(cr[0].y * h - 30.f) < 1.5f);
		CHECK(std::fabs(cr[1].y * h - 70.f) < 1.5f);
	}
	CHECK(sc.crossings(0.1f, cr, 16) == 0); // left of the bar
	// Voices: a contour keeps its channel for as long as it is under the scan line.
	Voices v;
	v.update(cr, n);
	int c0 = -1;
	for (int ch = 0; ch < v.channels; ch++) if (v.gate[ch] && v.trig[ch] && std::fabs(v.y[ch] - cr[0].y) < 1e-6f) c0 = ch;
	CHECK(c0 >= 0);
	n = sc.crossings(0.6f, cr, 16);
	v.update(cr, n);
	CHECK(c0 >= 0 && v.gate[c0] && !v.trig[c0]);
	n = sc.crossings(0.95f, cr, 16);
	v.update(cr, n);
	for (int ch = 0; ch < v.channels; ch++) CHECK(!v.gate[ch]);
}

static bool loadFile(const char* path, Rgba& img) {
	FILE* f = std::fopen(path, "rb");
	if (!f) return false;
	std::vector<uint8_t> b;
	uint8_t buf[65536];
	size_t n;
	while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
	std::fclose(f);
	return decodeImage(b.data(), b.size(), img);
}

static void testLineAngles(const Scene& sc) {
	// Scanline's test card (800x600): 8 horizontal 3-px strokes at y = 80 + 60k for x in 40..240.
	Crossing cr[16];
	int n = sc.crossings(140.f / 800.f, cr, 16);
	int found = 0;
	for (int i = 0; i < n; i++) {
		if (cr[i].y < 60.f / 600.f) continue; // the "HORIZONTAL" caption
		int k = (int) std::lround((cr[i].y * 600.f - 80.f) / 60.f);
		CHECK(k >= 0 && k < 8 && std::fabs(cr[i].y * 600.f - (80.f + 60.f * k)) < 3.f);
		found++;
	}
	CHECK(found == 8); // one crossing per stroke: its two edges merge
	// Vertical strokes (x = 300..500) never sound between their end caps.
	CHECK(sc.crossings(320.f / 800.f, cr, 16) == 0);
	// 45-degree strokes do.
	CHECK(sc.crossings(700.f / 800.f, cr, 16) >= 3);
}

// Top-to-bottom scans use the image turned a quarter: the horizontal strokes of the test card become crossings of
// a horizontal scan line that rise in pitch from left to right; the vertical strokes now sound.
static void testVertical(const Rgba& img) {
	ScanSet s;
	buildScanSet(s, toGray(img.px.data(), img.w, img.h, 4, 1024), SceneParams());
	Crossing cr[16];
	// Scan line at y = 300 (between the stroke ends at 80 and 500): the 6 vertical strokes at x = 300..500.
	const float x = ScanSet::sceneX(DIR_TOP_BOTTOM, 300.f / 600.f);
	int n = s.scene(DIR_TOP_BOTTOM).crossings(x, cr, 16);
	int found = 0;
	for (int i = 0; i < n; i++) {
		const float ox = (1.f - cr[i].y) * 800.f; // back to the original x
		if (ox > 280.f && ox < 520.f) {			int k = (int) std::lround((ox - 300.f) / 40.f);
			CHECK(k >= 0 && k < 6 && std::fabs(ox - (300.f + 40.f * k)) < 3.f);
			found++;
		}
	}
	CHECK(found == 6);
	// Crossings come out top first = highest pitch = rightmost.
	for (int i = 1; i < n; i++) CHECK(cr[i].y >= cr[i - 1].y);
	// Bottom-to-top is the same scene read backwards.
	CHECK(std::fabs(ScanSet::sceneX(DIR_BOTTOM_TOP, 0.25f) - 0.75f) < 1e-6f);
	CHECK(ScanSet::sceneX(DIR_RIGHT_LEFT, 0.f) < 1.f);
	CHECK(&s.scene(DIR_LEFT_RIGHT) == &s.across && &s.scene(DIR_BOTTOM_TOP) == &s.down);
}

static void testRootAndScales() {
	// D major (root 2): C# is in, C is not.
	CHECK(std::fabs(quantize(1.f / 12.f, 0xAB5, 2) - 1.f / 12.f) < 1e-6f);
	CHECK(std::fabs(quantize(0.1f / 12.f, 0xAB5, 2) - 1.f / 12.f) < 1e-6f); // C is out: nearest of B (1.1 away) and C# (0.9)
	for (int k = 0; k < NUM_SCALES; k++) CHECK((SCALES[k].mask & 1) && SCALES[k].mask <= 0xFFF); // every scale has its root
	// SENS 0.5 = Scanline's thresholds; higher = more sensitive.
	CHECK(std::fabs(edgeForSens(0.5f).high - EdgeParams().high) < 1e-6f);
	CHECK(edgeForSens(1.f).high < edgeForSens(0.f).high);
}

static void testScanner() {
	// Two bars at different heights: the top line follows the higher one and retriggers when it changes.
	int w = 200, h = 100;
	std::vector<uint8_t> px((size_t) w * h, 0);
	for (int y = 20; y < 30; y++) for (int x = 20; x < 100; x++) px[(size_t) y * w + x] = 255;
	for (int y = 60; y < 70; y++) for (int x = 60; x < 180; x++) px[(size_t) y * w + x] = 255;
	Scene sc = buildScene(toGray(px.data(), w, h, 1, 640), SceneParams());
	Scanner s;
	s.setChannels(4);
	int topTrigs = 0, gateRises = 0;
	bool wasGate = false;
	for (int i = 0; i < 2000; i++) {
		s.process(&sc, i / 2000.f, true, 0.015f);
		topTrigs += s.topTrig;
		gateRises += s.topGate && !wasGate;
		wasGate = s.topGate;
	}
	CHECK(gateRises == 1);   // the bars overlap in x (60..100): the gate never drops between them
	CHECK(topTrigs == 2);    // upper bar, then the lower one when the upper ends
	s.process(&sc, 0.5f, false, 0.015f); // stopped
	CHECK(!s.topGate);
	for (int ch = 0; ch < 4; ch++) CHECK(!s.voices.gate[ch]);
	s.setChannels(2);
	CHECK(s.voices.channels == 2);
}

// --- timing grid and retrigger ----------------------------------------------------------------------------------

// A slope rising from y = 80 at x = 10 to y = 20 at x = 190 (filled below), 200 x 100: one crossing per column.
static Scene slopeScene() {
	int w = 200, h = 100;
	std::vector<uint8_t> px((size_t) w * h, 0);
	for (int x = 10; x < 190; x++) {
		const int top = (int) std::lround(80.f - 60.f * (x - 10) / 180.f);
		for (int y = top; y < h; y++) px[(size_t) y * w + x] = 255;
	}
	return buildScene(toGray(px.data(), w, h, 1, 640), SceneParams());
}

struct GridRun {
	int rises = 0, trigs = 0;      // top line output
	int pitchChanges = 0;          // top-line pitch changes while held that were not on a step edge
	int shortestLow = 1 << 30, longestLow = 0; // gate-low runs between two high runs
	bool matchesVoices = true;     // RETRIG_OFF: output gate/trig == Scanner's on every channel
	int minTrigGap = 1 << 30;      // fewest samples between two top-line triggers
};

static GridRun runGrid(const Scene& sc, int steps, int mode, int gap, bool quant = false) {
	const int N = SR; // one scan per second
	Scanner s;
	s.setChannels(4);
	Restrike top, poly[Voices::MAX_CH];
	GridRun r;
	int lastStep = -1, low = 0;
	bool was = false, seenHigh = false;
	float lastPitch = 0.f;
	int lastTrig = -1;
	for (int i = 0; i < N; i++) {
		const float progress = (float) i / N;
		const int k = gridStep(progress, steps);
		const bool edge = k >= 0 && k != lastStep;
		lastStep = k;
		s.process(&sc, gridProgress(progress, steps), true, 0.015f);
		auto pitch = [&](float y) {
			const float v = pitchOf(y, 3.f, 0.f);
			return quant ? quantize(v, 0xAB5, 0) : v;
		};
		const float p = pitch(s.topY);
		top.process(s.topGate, s.topTrig, p, edge, mode, gap);
		for (int ch = 0; ch < s.voices.channels; ch++) {
			poly[ch].process(s.voices.gate[ch], s.voices.trig[ch], pitch(s.voices.y[ch]), edge, mode, gap);
			if (poly[ch].gate != s.voices.gate[ch] || poly[ch].trig != s.voices.trig[ch]) r.matchesVoices = false;
		}
		if (top.gate != s.topGate || top.trig != s.topTrig) r.matchesVoices = false;
		r.trigs += top.trig;
		if (top.trig) {
			if (lastTrig >= 0) r.minTrigGap = std::min(r.minTrigGap, i - lastTrig);
			lastTrig = i;
		}
		if (top.gate && !was) {
			r.rises++;
			if (seenHigh) {
				r.shortestLow = std::min(r.shortestLow, low);
				r.longestLow = std::max(r.longestLow, low);
			}
		}
		if (top.gate) seenHigh = true;
		low = top.gate ? 0 : low + 1;
		if (s.topGate && was && p != lastPitch && !edge) r.pitchChanges++;
		was = top.gate;
		lastPitch = p;
	}
	return r;
}

static void testGrid() {
	CHECK(gridStep(0.3f, 0) == -1);
	CHECK(gridProgress(0.3f, 0) == 0.3f);
	CHECK(gridStep(0.f, 4) == 0 && gridStep(0.5f, 4) == 2 && gridStep(0.999f, 4) == 3 && gridStep(1.f, 4) == 3);
	for (int g = 1; g < NUM_GRID; g++) { // a phase exactly on a boundary is in the new step
		const int n = GRID_STEPS[g];
		for (int k = 0; k < n; k++) CHECK(gridStep((float) ((double) k / n), n) == k);
	}
	CHECK(std::fabs(gridProgress(0.30f, 8) - 0.25f) < 1e-6f);

	{ // NOTE hysteresis: fluttering across a half-semitone boundary doesn't strike; a real move does.
		Restrike r;
		r.process(true, true, 28.f / 12.f, false, RETRIG_NOTE, 4);
		int strikes = 0;
		for (int i = 0; i < 100; i++) {
			r.process(true, false, (i & 1 ? 28.45f : 28.6f) / 12.f, false, RETRIG_NOTE, 4);
			strikes += !r.gate;
		}
		CHECK(strikes == 0);
		r.process(true, false, 28.7f / 12.f, false, RETRIG_NOTE, 4);
		CHECK(!r.gate);
		for (int i = 0; i < 3; i++) r.process(true, false, 28.7f / 12.f, false, RETRIG_NOTE, 4);
		CHECK(!r.gate && !r.trig);
		r.process(true, false, 28.7f / 12.f, false, RETRIG_NOTE, 4);
		CHECK(r.gate && r.trig); // gate low for exactly 4 samples, then the strike
	}

	{ // A new line while the gate is up (the top line jumping between edges): the gate drops for the gap, then strikes.
		Restrike r;
		r.process(true, true, 1.f, false, RETRIG_OFF, 4);
		CHECK(r.gate && r.trig);
		r.process(true, true, 2.f, false, RETRIG_OFF, 4);
		CHECK(!r.gate && !r.trig);
		for (int i = 0; i < 3; i++) r.process(true, false, 2.f, false, RETRIG_OFF, 4);
		CHECK(!r.gate && !r.trig);
		r.process(true, false, 2.f, false, RETRIG_OFF, 4);
		CHECK(r.gate && r.trig);
	}

	const Scene sc = slopeScene();
	const int gap = SR / 1000;
	// Grid off, retrigger off: exactly the Scanner's gates and triggers (the module before this feature).
	GridRun off = runGrid(sc, 0, RETRIG_OFF, gap);
	CHECK(off.matchesVoices);
	CHECK(off.rises == 1 && off.trigs == 1);
	CHECK(off.pitchChanges > 1000); // free glide
	// Grid on (8 steps), retrigger off: one legato note whose pitch only moves on step edges.
	GridRun g8 = runGrid(sc, 8, RETRIG_OFF, gap);
	CHECK(g8.rises == 1 && g8.trigs == 1);
	CHECK(g8.pitchChanges == 0);
	CHECK(g8.matchesVoices);
	// STEP: the line is under the scan at the starts of steps 1..7 (x = 0.125 .. 0.875): a strike on each.
	GridRun st = runGrid(sc, 8, RETRIG_STEP, gap);
	CHECK(st.rises == 7 && st.trigs == 7);
	CHECK(st.shortestLow == gap && st.longestLow == gap);
	// STEP without a grid never re-strikes.
	CHECK(runGrid(sc, 0, RETRIG_STEP, gap).matchesVoices);
	// NOTE, unquantised glide over ~1.8 octaves: the first strike plus one per semitone passed, each gap exactly 1 ms,
	// and no double strikes at a semitone boundary (the slope takes ~40 ms per semitone).
	GridRun nt = runGrid(sc, 0, RETRIG_NOTE, gap);
	CHECK(nt.trigs >= 20 && nt.trigs <= 26 && nt.rises == nt.trigs);
	CHECK(nt.minTrigGap > SR / 100);
	CHECK(nt.shortestLow == gap && nt.longestLow == gap);
	// NOTE quantised to C major: fewer strikes (only scale notes), and never more than one per step with a grid.
	GridRun nq = runGrid(sc, 0, RETRIG_NOTE, gap, true);
	CHECK(nq.trigs >= 11 && nq.trigs < nt.trigs);
	GridRun nq8 = runGrid(sc, 8, RETRIG_NOTE, gap, true);
	CHECK(nq8.trigs >= 2 && nq8.trigs <= 7);
	// Zero gap: the gate stays high and only the trigger marks the strike.
	GridRun z = runGrid(sc, 8, RETRIG_STEP, 0);
	CHECK(z.rises == 1 && z.trigs == 7);
	std::printf("grid: STEP x8 %d strikes, NOTE glide %d (min %.1f ms apart), NOTE C major %d (x8 grid: %d)\n", st.trigs, nt.trigs,
	            nt.minTrigGap * 1e3 / SR, nq.trigs, nq8.trigs);
}

// --- chords -----------------------------------------------------------------------------------------------------

static bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

static void testChords() {
	const uint16_t MAJ = 0xAB5;
	// Scale steps in C major from C: E is 2 steps up, G 4, the next C 7.
	CHECK(near(scaleStep(0.f, 2, MAJ, 0), 4 / 12.f));
	CHECK(near(scaleStep(0.f, 4, MAJ, 0), 7 / 12.f));
	CHECK(near(scaleStep(0.f, 7, MAJ, 0), 1.f));
	CHECK(near(scaleStep(1.1f / 12.f, 0, MAJ, 0), 2 / 12.f)); // off-scale snaps to the nearest scale note first: D
	CHECK(near(scaleStep(0.4f / 12.f, 0, MAJ, 0), 0.f));       // ... or C
	float t[8];
	// Off.
	CHECK(buildChord(0.f, 0, MAJ, 0, t) == 0);
	// D minor triad in C major: D F A.
	CHECK(buildChord(2 / 12.f, 1, MAJ, 0, t) == 3);
	CHECK(near(t[0], 2 / 12.f) && near(t[1], 5 / 12.f) && near(t[2], 9 / 12.f));
	// G7 in C major: G B D F.
	CHECK(buildChord(7 / 12.f, 2, MAJ, 0, t) == 4);
	CHECK(near(t[0], 7 / 12.f) && near(t[1], 11 / 12.f) && near(t[2], 14 / 12.f) && near(t[3], 17 / 12.f));
	// 13th on C: C E G B D F A, all in the scale and rising.
	CHECK(buildChord(0.f, 5, MAJ, 0, t) == 7);
	const int c13[7] = {0, 4, 7, 11, 14, 17, 21};
	for (int k = 0; k < 7; k++) CHECK(near(t[k], c13[k] / 12.f));
	// A root off the scale snaps first; root key D: D major triad on D = D F# A.
	CHECK(buildChord(2.4f / 12.f, 1, MAJ, 2, t) == 3);
	CHECK(near(t[0], 2 / 12.f) && near(t[1], 6 / 12.f) && near(t[2], 9 / 12.f));
	// Negative voltages (an octave down) work the same.
	CHECK(buildChord(-1.f, 1, MAJ, 0, t) == 3 && near(t[0], -1.f) && near(t[1], -8 / 12.f) && near(t[2], -5 / 12.f));

	// Strum up, 10 samples apart: tone k opens at 10k with one trigger each; held low closes all at once.
	Strum s;
	int trigAt[3] = {-1, -1, -1};
	for (int i = 0; i < 40; i++) {
		s.process(true, i == 0, 3, 10);
		for (int k = 0; k < 3; k++) if (s.trig[k]) { CHECK(trigAt[k] < 0); trigAt[k] = i; }
		if (i == 5) CHECK(s.gate[0] && !s.gate[1] && !s.gate[2]);
	}
	CHECK(trigAt[0] == 0 && trigAt[1] == 10 && trigAt[2] == 20);
	CHECK(!s.gate[3]); // beyond the chord
	s.process(false, false, 3, 10);
	CHECK(!s.gate[0] && !s.gate[1] && !s.gate[2]);
	// Strum down: highest tone first.
	Strum d;
	int downAt[3] = {-1, -1, -1};
	for (int i = 0; i < 40; i++) {
		d.process(true, i == 0, 3, -10);
		for (int k = 0; k < 3; k++) if (d.trig[k]) downAt[k] = i;
	}
	CHECK(downAt[2] == 0 && downAt[1] == 10 && downAt[0] == 20);
	// No strum: all together. A new strike restarts the strum.
	Strum z;
	z.process(true, true, 4, 0);
	CHECK(z.trig[0] && z.trig[1] && z.trig[2] && z.trig[3]);
	Strum r;
	for (int i = 0; i < 15; i++) r.process(true, i == 0, 3, 10);
	r.process(true, true, 3, 10);
	CHECK(r.trig[0] && !r.gate[1]);

	// On the slope with RETRIG Note (quantised root): one chord strike per new root, each a triad in C major,
	// an octave below the top line.
	const Scene sc = slopeScene();
	Scanner sn;
	Restrike rs;
	Strum st;
	int strikes = 0, roots = 0, lastRoot = -999;
	bool ok = true;
	for (int i = 0; i < SR; i++) {
		sn.process(&sc, (float) i / SR, true, 0.015f);
		const float rootV = quantize(pitchOf(sn.topY, 3.f, 0.f), MAJ, 0) - 1.f;
		rs.process(sn.topGate, sn.topTrig, rootV, false, RETRIG_NOTE, SR / 1000);
		float tones[8];
		const int n = buildChord(rootV, 1, MAJ, 0, tones);
		st.process(rs.gate, rs.trig, n, SR / 100);
		strikes += st.trig[0];
		if (sn.topGate) {
			const int r12 = (int) std::lround(rootV * 12.f);
			if (r12 != lastRoot) { roots++; lastRoot = r12; }
			for (int k = 0; k < n; k++) {
				const int sem = (((int) std::lround(tones[k] * 12.f) % 12) + 12) % 12;
				if (!(MAJ & (1 << sem))) ok = false;
				if (k && !(tones[k] > tones[k - 1])) ok = false;
			}
		}
	}
	CHECK(ok);
	CHECK(strikes == roots && roots >= 11);
	std::printf("chords: %d triads struck along the slope\n", strikes);
}

// --- radar ------------------------------------------------------------------------------------------------------

static Scene radarOf(const std::vector<uint8_t>& px, int w, int h) {
	ScanSet s;
	buildScanSet(s, toGray(px.data(), w, h, 1, 640), SceneParams());
	return s.radar;
}

static void testRadar() {
	const int w = 200, h = 200;
	const float R = std::hypot(100.f, 100.f);
	auto fill = [&](std::vector<uint8_t>& px, int x0, int y0, int x1, int y1) {
		for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) px[(size_t) y * w + x] = 255;
	};
	CHECK(near(ScanSet::sceneX(DIR_RADAR, 0.3f), 0.3f));
	{ // polar basics: 12 o'clock = 0, 3 o'clock = 0.25, clockwise; corners at r = 1
		Polar p = toPolar(0.5f, 0.f, w, h);
		CHECK(near(p.a, 0.f) && std::fabs(p.r - 100.f / R) < 1e-4f);
		CHECK(near(toPolar(1.f, 0.5f, w, h).a, 0.25f) && near(toPolar(0.5f, 1.f, w, h).a, 0.5f) && near(toPolar(0.f, 0.5f, w, h).a, 0.75f));
		CHECK(near(toPolar(1.f, 1.f, w, h).r, 1.f));
	}
	Crossing cr[16];
	{ // A disc of radius 60 at the centre: one crossing at every angle, at r = 60 / R, including either side of 12 o'clock.
		std::vector<uint8_t> px((size_t) w * h, 0);
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
			if (std::hypot(x + 0.5f - 100.f, y + 0.5f - 100.f) < 60.f) px[(size_t) y * w + x] = 255;
		const Scene sc = radarOf(px, w, h);
		const float a[] = {0.0001f, 0.05f, 0.125f, 0.25f, 0.4f, 0.5f, 0.75f, 0.9f, 0.9999f};
		for (float x : a) {
			const int n = sc.crossings(x, cr, 16);
			CHECK(n == 1);
			if (n == 1) CHECK(std::fabs((1.f - cr[0].y) - 60.f / R) < 0.02f);
		}
		// A full sweep: one contour, so the top line holds one note all the way round (even across the seam and
		// wherever the contour's trace started).
		Scanner s;
		int trigs = 0, rises = 0;
		bool was = false;
		for (int i = 0; i < 4000; i++) {
			s.process(&sc, ScanSet::sceneX(DIR_RADAR, i / 4000.f), true, 0.015f);
			trigs += s.topTrig;
			rises += s.topGate && !was;
			was = s.topGate;
		}
		CHECK(trigs == 1 && rises == 1);
	}
	{ // A horizontal bar above the centre (y 48..52, x 20..180) plus the disc's edge further out at the top.
		std::vector<uint8_t> px((size_t) w * h, 0);
		fill(px, 20, 48, 180, 52);
		const Scene sc = radarOf(px, w, h);
		// MERGE 5%: the bar's two edges, 4 px apart, become one crossing at its middle.
		int n = sc.crossings(0.0001f, cr, 16, 0.05f); // straight up: the bar at distance 50
		CHECK(n == 1 && std::fabs((1.f - cr[0].y) - 50.f / R) < 0.02f);
		CHECK(sc.crossings(0.0001f, cr, 16, 0.f) == 2); // without MERGE: both edges
		n = sc.crossings(0.125f, cr, 16, 0.05f); // up-right at 45 degrees: the bar at (150, 50), distance 50 * sqrt 2
		CHECK(n == 1 && std::fabs((1.f - cr[0].y) - 50.f * std::sqrt(2.f) / R) < 0.02f);
		CHECK(sc.crossings(0.25f, cr, 16) == 0); // 3 o'clock and 6 o'clock miss it
		CHECK(sc.crossings(0.5f, cr, 16) == 0);
	}
	{ // A bar along the 3 o'clock ray (y 98..102, x 110..190): its long edges lie along the ray and never sound.
		std::vector<uint8_t> px((size_t) w * h, 0);
		fill(px, 110, 98, 190, 102);
		const Scene sc = radarOf(px, w, h);
		const float a[] = {0.245f, 0.25f, 0.255f};
		for (float x : a) {
			const int n = sc.crossings(x, cr, 16);
			for (int i = 0; i < n; i++) {
				const float r = 1.f - cr[i].y;
				CHECK(!(r > 0.15f && r < 0.6f)); // only the end caps (r ~ 0.07 and 0.64) may cross
			}
		}
	}
	{ // Outermost first: the top line is the crossing furthest from the centre (the highest pitch).
		std::vector<uint8_t> px((size_t) w * h, 0);
		fill(px, 60, 70, 140, 74);   // near bar, distance ~28
		fill(px, 40, 20, 160, 24);   // far bar, distance ~78
		const Scene sc = radarOf(px, w, h);
		const int n = sc.crossings(0.0001f, cr, 16, 0.05f);
		CHECK(n == 2 && cr[0].y < cr[1].y && std::fabs((1.f - cr[0].y) - 78.f / R) < 0.03f);
	}
}

int main(int argc, char** argv) {
	testQuantize();
	testRootAndScales();
	testScanner();
	testGrid();
	testChords();
	testRadar();
	testSynthetic();

	SceneParams sp;
	{
		int w = 640, h = 400;
		std::vector<uint8_t> img = makeSkyline(w, h);
		stbi_write_png("tests/out/rekja_skyline_src.png", w, h, 3, img.data(), w * 3);
		run("skyline", img.data(), w, h, 3, sp, 8.f);
		SceneParams sens = sp; // same picture with the edge thresholds at a third: the hills appear
		sens.edge.low *= 0.33f;
		sens.edge.high *= 0.33f;
		run("skyline_sens", img.data(), w, h, 3, sens, 8.f);
	}
	{
		Rgba img;
		CHECK(loadFile("tests/rekja/line_angles.png", img));
		if (img.w) {
			run("line_angles", img.px.data(), img.w, img.h, 4, sp, 8.f);
			// line_angles is 800 px wide, so it was halved to 400x300; check on a full-size build too
			testLineAngles(buildScene(toGray(img.px.data(), img.w, img.h, 4, 1024), sp));
			testVertical(img);
		}
	}
	for (int a = 1; a < argc; a++) {
		Rgba img;
		if (!loadFile(argv[a], img)) { std::printf("cannot load %s\n", argv[a]); continue; }
		std::string name = argv[a];
		size_t s = name.find_last_of("/\\");
		if (s != std::string::npos) name = name.substr(s + 1);
		name = name.substr(0, name.find_last_of('.'));
		run(name, img.px.data(), img.w, img.h, 4, sp, 12.f);
	}

	if (failures) { std::printf("rekja: %d failure(s)\n", failures); return 1; }
	std::printf("rekja: all checks passed\n");
	return 0;
}