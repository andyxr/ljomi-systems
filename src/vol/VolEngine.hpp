// Vol - routes CV gates to audible lanes (no Rack dependency, unit-testable).
//
// Six stems play in sync from one master clock, exactly as in Tracker (FluxEngine.hpp Lane/Voice/Sample).
// Each lane has one selected effect (or none). A rising gate goes to a random lane whose selected effect
// would actually be heard: the loudest 10 ms block of the audio that effect is about to play must be above
// the threshold. Loudness comes from a per-block map built on the loader thread, so the check looks ahead.
// No such lane: the gate is dropped. The effect holds while the gate is high and releases Flux-style.
#pragma once
#include "tracker/FluxEngine.hpp"
#include <cmath>
#include <vector>

namespace vol {

using tapejam::FX_NONE;
using tapejam::FX_REVERSE;
using tapejam::FX_ROLL;
using tapejam::FX_STOP;
using tapejam::FX_STUTTER;
using tapejam::Grid;
using tapejam::Lane;
using tapejam::Sample;
using tapejam::NUM_FX;
using tapejam::NUM_LANES;

static const int NUM_COLS = 4;
// Panel column order (REV, ROLL, STOP, STUT) -> engine effect.
static const int COL_FX[NUM_COLS] = {FX_REVERSE, FX_ROLL, FX_STOP, FX_STUTTER};
static const double BLOCK_SEC = 0.010;   // loudness map resolution
static const double REV_LOOKBACK = 0.25; // reverse plays the audio before the engage point; check this much of it

// A loaded stem plus its loudness map: RMS (both channels) of each BLOCK_SEC block. Built off the audio thread.
struct Stem : Sample {
	std::vector<float> blockRms;
	double blockSec = BLOCK_SEC;

	void analyse() {
		const int64_t n = std::max<int64_t>(1, (int64_t) std::llround(BLOCK_SEC * sampleRate));
		blockSec = n / sampleRate;
		blockRms.assign((size_t) ((frames + n - 1) / n), 0.f);
		for (size_t b = 0; b < blockRms.size(); b++) {
			const int64_t i0 = (int64_t) b * n, i1 = std::min(frames, i0 + n);
			double acc = 0.0;
			for (int64_t i = i0; i < i1; i++) {
				const double l = data[2 * i] * (1.0 / 32768.0), r = data[2 * i + 1] * (1.0 / 32768.0);
				acc += l * l + r * r;
			}
			blockRms[b] = (float) std::sqrt(acc / (2.0 * (double) (i1 - i0)));
		}
	}

	// Loudest block overlapping stem time [t0, t1). Outside the file is silence.
	float peakRms(double t0, double t1) const {
		if (blockRms.empty() || t1 <= t0)
			return 0.f;
		const int64_t nb = (int64_t) blockRms.size();
		int64_t b0 = (int64_t) std::floor(t0 / blockSec), b1 = (int64_t) std::ceil(t1 / blockSec);
		b0 = std::max<int64_t>(0, b0);
		b1 = std::min(nb, b1);
		float m = 0.f;
		for (int64_t b = b0; b < b1; b++)
			m = std::max(m, blockRms[(size_t) b]);
		return m;
	}

	// Loudness at one instant (for the screens).
	float rmsAt(double t) const {
		return peakRms(t, t + 1e-9);
	}
};

inline float dbToLin(float db) {
	return std::pow(10.f, db / 20.f);
}

// Stem time an effect engaged at master time t will play. Mirrors evalVoice()/Lane::setGate().
inline void effectWindow(int fx, double t, const Grid& g, double lenBeats, double& t0, double& t1) {
	const double len = std::max(1e-3, lenBeats * g.beatLen);
	switch (fx) {
		case FX_ROLL: // the grid slice containing t, repeated
			t0 = g.offset + std::floor((t - g.offset) / len) * len;
			t1 = t0 + len;
			break;
		case FX_REVERSE: // backwards from t
			t0 = t - REV_LOOKBACK;
			t1 = t;
			break;
		case FX_STOP: // the tape winds down over len and covers half of it
			t0 = t;
			t1 = t + 0.5 * len;
			break;
		default: // stutter gates the plain stem
			t0 = t;
			t1 = t + len;
			break;
	}
}

// One effect per lane, like radio buttons. on[c] = button state now; sel = selected column (-1 none), updated.
// A button that has just come on becomes the selection; returns a bitmask of columns that must be switched off.
inline int radioSelect(const bool on[NUM_COLS], bool wasOn[NUM_COLS], int& sel) {
	for (int c = 0; c < NUM_COLS; c++) {
		if (on[c] && !wasOn[c])
			sel = c;
		wasOn[c] = on[c];
	}
	if (sel >= 0 && !on[sel])
		sel = -1;
	int clear = 0;
	for (int c = 0; c < NUM_COLS; c++) {
		if (on[c] && c != sel) {
			clear |= 1 << c;
			wasOn[c] = false;
		}
	}
	return clear;
}

// Routes a mono gate to one lane at a time.
struct Router {
	int activeLane = -1;
	int activeFx = FX_NONE;
	uint32_t hits[NUM_LANES] = {}; // events delivered per lane (screens flash on change)
	uint32_t dropped = 0;

	// Lanes whose selected effect would be heard at master time t. Returns the count, fills out[].
	static int eligible(const Stem* const stems[NUM_LANES], const int selFx[NUM_LANES], double t, const Grid& g,
		const double lenBeats[NUM_FX], float thresholdLin, int out[NUM_LANES]) {
		int n = 0;
		for (int i = 0; i < NUM_LANES; i++) {
			const Stem* s = stems[i];
			const int fx = selFx[i];
			if (!s || s->frames <= 0 || fx == FX_NONE)
				continue;
			double t0, t1;
			effectWindow(fx, t, g, lenBeats[fx], t0, t1);
			if (s->peakRms(t0, t1) >= thresholdLin)
				out[n++] = i;
		}
		return n;
	}

	// Rising gate. rnd in [0, 1). Returns the chosen lane, or -1 when the event is dropped.
	int gateOn(Lane lanes[NUM_LANES], const Stem* const stems[NUM_LANES], const int selFx[NUM_LANES], double t,
		const Grid& g, const double lenBeats[NUM_FX], float thresholdLin, double rnd) {
		int cand[NUM_LANES];
		const int n = eligible(stems, selFx, t, g, lenBeats, thresholdLin, cand);
		if (n == 0) {
			dropped++;
			return -1;
		}
		const int lane = cand[std::min(n - 1, (int) (rnd * n))];
		activeLane = lane;
		activeFx = selFx[lane];
		lanes[lane].setGate(activeFx, true, t, g, lenBeats[activeFx]);
		hits[lane]++;
		return lane;
	}

	// Falling gate: release whatever the rising edge engaged (even if the lane's selection changed since).
	void gateOff(Lane lanes[NUM_LANES], double t, const Grid& g) {
		if (activeLane >= 0)
			lanes[activeLane].setGate(activeFx, false, t, g, 1.0);
		activeLane = -1;
		activeFx = FX_NONE;
	}
};

} // namespace vol
