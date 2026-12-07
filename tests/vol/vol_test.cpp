// Vol engine tests (no Rack): loudness map, effect windows, routing to audible lanes only, radio buttons,
// and the Flux invariant (bit-identical to an untouched lane after release). Run: sh tests/run.sh
#include "vol/VolEngine.hpp"
#include <cstdio>
#include <cstdlib>

using namespace vol;

static int failures = 0;
#define CHECK(cond)                                                          \
	do {                                                                     \
		if (!(cond)) {                                                       \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
			failures++;                                                      \
		}                                                                    \
	} while (0)

static const double SR = 48000.0;

// A stem that is a 440 Hz sine of amplitude amp inside [loud0, loud1) seconds and silent elsewhere.
static Stem* makeStem(double dur, double loud0, double loud1, double amp = 0.5) {
	Stem* s = new Stem;
	s->sampleRate = SR;
	s->frames = (int64_t) (dur * SR);
	s->data.resize((size_t) s->frames * 2);
	for (int64_t i = 0; i < s->frames; i++) {
		double t = i / SR;
		double v = (t >= loud0 && t < loud1) ? amp * std::sin(2 * 3.141592653589793 * 440.0 * t) : 0.0;
		int16_t q = (int16_t) std::lround(v * 32767.0);
		s->data[2 * i] = q;
		s->data[2 * i + 1] = q;
	}
	s->analyse();
	return s;
}

// Deterministic noise stem, loud everywhere.
static Stem* makeNoise(double dur) {
	Stem* s = new Stem;
	s->sampleRate = SR;
	s->frames = (int64_t) (dur * SR);
	s->data.resize((size_t) s->frames * 2);
	uint32_t x = 12345;
	for (auto& d : s->data) {
		x = x * 1664525u + 1013904223u;
		d = (int16_t) ((int32_t) (x >> 16) - 32768) / 2;
	}
	s->analyse();
	return s;
}

static void testLoudness() {
	Stem* s = makeStem(4.0, 1.0, 2.0);
	CHECK(std::fabs(s->peakRms(1.2, 1.3) - 0.5 / std::sqrt(2.0)) < 0.01);
	CHECK(s->peakRms(2.5, 3.0) == 0.f);
	CHECK(s->peakRms(0.5, 1.05) > 0.3f); // window just reaching into the loud part
	CHECK(s->peakRms(-1.0, -0.5) == 0.f); // before the file
	CHECK(s->peakRms(5.0, 6.0) == 0.f);   // after it
	delete s;
}

static void testWindows() {
	Grid g;
	g.beatLen = 0.5;
	double a, b;
	effectWindow(FX_ROLL, 1.3, g, 1.0, a, b);
	CHECK(std::fabs(a - 1.0) < 1e-9 && std::fabs(b - 1.5) < 1e-9);
	effectWindow(FX_REVERSE, 1.3, g, 1.0, a, b);
	CHECK(std::fabs(a - (1.3 - REV_LOOKBACK)) < 1e-9 && std::fabs(b - 1.3) < 1e-9);
	effectWindow(FX_STOP, 1.3, g, 1.0, a, b);
	CHECK(std::fabs(a - 1.3) < 1e-9 && std::fabs(b - 1.55) < 1e-9);
	effectWindow(FX_STUTTER, 1.3, g, 1.0, a, b);
	CHECK(std::fabs(a - 1.3) < 1e-9 && std::fabs(b - 1.8) < 1e-9);
}

static void testRadio() {
	bool on[NUM_COLS] = {}, was[NUM_COLS] = {};
	int sel = -1;
	CHECK(radioSelect(on, was, sel) == 0 && sel == -1);
	on[1] = true; // press ROLL
	CHECK(radioSelect(on, was, sel) == 0 && sel == 1);
	on[3] = true; // press STUT: ROLL must go off
	int clr = radioSelect(on, was, sel);
	CHECK(sel == 3 && clr == (1 << 1));
	on[1] = false; // the module switches it off
	CHECK(radioSelect(on, was, sel) == 0 && sel == 3);
	on[3] = false; // press STUT again: nothing selected
	CHECK(radioSelect(on, was, sel) == 0 && sel == -1);
	// Patch loaded with two buttons on: one survives.
	bool on2[NUM_COLS] = {true, false, true, false}, was2[NUM_COLS] = {};
	int sel2 = -1;
	clr = radioSelect(on2, was2, sel2);
	CHECK(sel2 == 2 && clr == 1);
}

static void testRouting() {
	Grid g;
	g.beatLen = 0.5;
	double lenBeats[NUM_FX] = {1.0, 1.0, 1.0, 1.0};
	const float thr = dbToLin(-30.f);
	// Lane i is loud in [i, i + 1) s. Lane 5 is empty, lane 4 has no effect selected.
	Stem* own[NUM_LANES] = {};
	const Stem* stems[NUM_LANES] = {};
	for (int i = 0; i < 5; i++)
		stems[i] = own[i] = makeStem(8.0, i, i + 1.0);
	int sel[NUM_LANES] = {FX_STUTTER, FX_STUTTER, FX_REVERSE, FX_ROLL, FX_NONE, FX_STUTTER};
	Lane lanes[NUM_LANES];
	Router r;

	// t = 1.5: only lane 1 is loud ahead (stutter looks at [1.5, 2.0)).
	for (int k = 0; k < 50; k++) {
		int got = r.gateOn(lanes, stems, sel, 1.5, g, lenBeats, thr, k / 50.0);
		CHECK(got == 1);
		CHECK(lanes[1].activeFx() == FX_STUTTER);
		r.gateOff(lanes, 1.5, g);
		CHECK(lanes[1].activeFx() == FX_NONE);
	}

	// t = 3.1: reverse (lane 2) looks back into [2.85, 3.1): loud. Roll (lane 3) slice [3.0, 3.5): loud.
	// Stutter lanes 0/1 are silent there. Both 2 and 3 must be picked over many tries, nothing else.
	int count[NUM_LANES] = {};
	for (int k = 0; k < 200; k++) {
		int got = r.gateOn(lanes, stems, sel, 3.1, g, lenBeats, thr, (k + 0.5) / 200.0);
		CHECK(got == 2 || got == 3);
		if (got >= 0)
			count[got]++;
		r.gateOff(lanes, 3.1, g);
	}
	CHECK(count[2] > 50 && count[3] > 50);

	// Lane 4 is loud at 4.5 but has no effect selected; lane 5 is empty: dropped.
	uint32_t d0 = r.dropped;
	CHECK(r.gateOn(lanes, stems, sel, 4.5, g, lenBeats, thr, 0.3) == -1);
	CHECK(r.dropped == d0 + 1);
	for (int i = 0; i < NUM_LANES; i++)
		CHECK(lanes[i].activeFx() == FX_NONE);
	r.gateOff(lanes, 4.5, g); // a falling edge after a dropped event does nothing
	for (int i = 0; i < NUM_LANES; i++)
		CHECK(lanes[i].activeFx() == FX_NONE);

	// Threshold above the stems' level (-9 dB RMS): everything dropped.
	CHECK(r.gateOn(lanes, stems, sel, 1.5, g, lenBeats, dbToLin(-6.f), 0.5) == -1);

	// Selection changes while held: the engaged effect still releases.
	CHECK(r.gateOn(lanes, stems, sel, 1.5, g, lenBeats, thr, 0.5) == 1);
	sel[1] = FX_ROLL;
	r.gateOff(lanes, 1.6, g);
	CHECK(lanes[1].activeFx() == FX_NONE);
	CHECK(!lanes[1].held[FX_STUTTER]);

	for (Stem* s : own)
		delete s;
}

// Drive a lane through the router (gate on at sample A, off at B) beside an untouched reference lane:
// after release plus the crossfade the outputs must match bit for bit, with no click on the way.
static void testFluxReturn() {
	Stem* noise = makeNoise(3.0);
	const Stem* stems[NUM_LANES] = {noise};
	int sel[NUM_LANES] = {FX_REVERSE, FX_NONE, FX_NONE, FX_NONE, FX_NONE, FX_NONE};
	double lenBeats[NUM_FX] = {0.25, 1.0, 1.0, 0.25};
	Grid g;
	g.beatLen = 0.5;
	const float dxf = 1.f / (0.008f * (float) SR);
	for (int fx : {FX_REVERSE, FX_ROLL, FX_STOP, FX_STUTTER}) {
		sel[0] = fx;
		Lane lanes[NUM_LANES], ref;
		Router r;
		const int A = 30000, B = 60000, N = 100000;
		const int settle = B + (int) (0.008 * SR) + 2;
		bool identical = true;
		for (int n = 0; n < N; n++) {
			double t = n / SR;
			if (n == A)
				CHECK(r.gateOn(lanes, stems, sel, t, g, lenBeats, dbToLin(-40.f), 0.0) == 0);
			if (n == B)
				r.gateOff(lanes, t, g);
			float l, rr, l2, r2;
			lanes[0].render(noise, t, g, dxf, l, rr);
			ref.render(noise, t, g, dxf, l2, r2);
			if (n >= settle && (l != l2 || rr != r2))
				identical = false;
		}
		CHECK(identical);
	}
	delete noise;
}

int main() {
	testLoudness();
	testWindows();
	testRadio();
	testRouting();
	testFluxReturn();
	if (failures) {
		std::printf("vol_test: %d failure(s)\n", failures);
		return 1;
	}
	std::printf("vol_test: all passed\n");
	return 0;
}
