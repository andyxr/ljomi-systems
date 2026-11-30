// Offline tests for the Tracker Flux engine. Build: see tests/run.sh
#define _USE_MATH_DEFINES
#include <cmath>
#include "FluxEngine.hpp"
#include "Chain.hpp"
#include "WavLoad.hpp"
#include "common/dr_wav.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

using namespace tapejam;

static const double SR = 48000.0;
static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

// Pure sine: any discontinuity shows up as a large sample-to-sample step.
static Sample makeSine(double seconds, double freq) {
	Sample s;
	s.sampleRate = SR;
	s.frames = (int64_t) (seconds * SR);
	s.data.resize(s.frames * 2);
	for (int64_t i = 0; i < s.frames; i++) {
		double v = 0.5 * std::sin(2 * M_PI * freq * i / SR);
		s.data[2 * i] = s.data[2 * i + 1] = (int16_t) (v * 32767);
	}
	return s;
}

// Rhythmic test loop at 120 BPM so effects are audible.
static Sample makeGroove(double seconds) {
	Sample s;
	s.sampleRate = 44100.0; // deliberately != engine rate
	s.frames = (int64_t) (seconds * s.sampleRate);
	s.data.resize(s.frames * 2);
	const double beat = 0.5;
	const double bassNotes[4] = {55.0, 65.41, 49.0, 73.42};
	uint32_t rng = 1;
	for (int64_t i = 0; i < s.frames; i++) {
		double t = i / s.sampleRate;
		double tb = std::fmod(t, beat);
		double t8 = std::fmod(t, beat / 2);
		double kick = std::sin(2 * M_PI * (50 + 120 * std::exp(-tb * 30)) * tb) * std::exp(-tb * 8);
		rng = rng * 1664525u + 1013904223u;
		double noise = ((rng >> 9) / 4194304.0) - 1.0;
		double hat = noise * std::exp(-t8 * 60) * 0.25;
		int bar = (int) (t / (beat * 4)) % 4;
		double bass = 0.3 * std::sin(2 * M_PI * bassNotes[bar] * t);
		double lead = 0.15 * std::sin(2 * M_PI * (440 + 220 * std::fmod(t, 2.0)) * t);
		double l = 0.6 * kick + hat + bass + lead;
		double r = 0.6 * kick + hat * 0.6 + bass + lead * 0.5;
		s.data[2 * i] = (int16_t) (std::max(-1.0, std::min(1.0, l * 0.7)) * 32767);
		s.data[2 * i + 1] = (int16_t) (std::max(-1.0, std::min(1.0, r * 0.7)) * 32767);
	}
	return s;
}

struct Event {
	double time;
	std::function<void(Lane&, double& t)> fn;
};

// Render 'secs' of a lane driven by events; also renders an untouched reference.
static void run(const Sample& s, double secs, std::vector<Event> events, std::vector<float>& out, std::vector<float>& ref, std::vector<int>& fxTrace, float mix = 1.f) {
	Grid g;
	g.beatLen = 0.5;
	Lane lane, refLane;
	bool gate[NUM_FX] = {};
	double lenBeats = 0.5;
	double t = 0;
	float dxf = 1.f / (0.008f * SR);
	size_t ev = 0;
	int64_t n = (int64_t) (secs * SR);
	out.assign(n * 2, 0.f);
	ref.assign(n * 2, 0.f);
	fxTrace.assign(n, FX_NONE);
	(void) gate;
	(void) lenBeats;
	for (int64_t i = 0; i < n; i++) {
		while (ev < events.size() && events[ev].time <= i / SR) {
			events[ev].fn(lane, t);
			ev++;
		}
		float l, r;
		lane.render(&s, t, g, dxf, l, r, mix);
		out[2 * i] = l;
		out[2 * i + 1] = r;
		refLane.render(&s, t, g, dxf, l, r);
		ref[2 * i] = l;
		ref[2 * i + 1] = r;
		fxTrace[i] = lane.activeFx();
		t += 1.0 / SR;
	}
}

static Grid G() {
	Grid g;
	g.beatLen = 0.5;
	return g;
}

static Event gateEv(double time, int fx, bool high, double lenBeats = 0.5) {
	return {time, [=](Lane& l, double& t) { l.setGate(fx, high, t, G(), lenBeats); }};
}

static float maxStep(const std::vector<float>& x, int64_t from, int64_t to) {
	float m = 0;
	for (int64_t i = std::max<int64_t>(from, 1); i < to; i++)
		m = std::max(m, std::fabs(x[2 * i] - x[2 * (i - 1)]));
	return m;
}

static float maxDiff(const std::vector<float>& a, const std::vector<float>& b, int64_t from, int64_t to) {
	float m = 0;
	for (int64_t i = from; i < to; i++)
		m = std::max(m, std::fabs(a[2 * i] - b[2 * i]));
	return m;
}

static void writeWav(const char* path, const std::vector<float>& st) {
	drwav_data_format fmt = {};
	fmt.container = drwav_container_riff;
	fmt.format = DR_WAVE_FORMAT_IEEE_FLOAT;
	fmt.channels = 2;
	fmt.sampleRate = (drwav_uint32) SR;
	fmt.bitsPerSample = 32;
	drwav w;
	if (!drwav_init_file_write(&w, path, &fmt, NULL)) {
		std::printf("  could not write %s\n", path);
		return;
	}
	drwav_write_pcm_frames(&w, st.size() / 2, st.data());
	drwav_uninit(&w);
}

static const char* FX_NAMES[NUM_FX] = {"roll", "reverse", "stop", "stutter"};

int main() {
	Sample sine = makeSine(6.0, 217.0); // not an integer number of cycles per loop
	// Natural step of a 0.5-amplitude 220 Hz sine is ~0.0144/sample.
	const float CLICK = 0.05f;

	// 1. Each effect: engage, release, verify Flux return and no clicks.
	for (int fx = 0; fx < NUM_FX; fx++) {
		std::printf("[%s] flux return\n", FX_NAMES[fx]);
		std::vector<float> out, ref;
		std::vector<int> tr;
		run(sine, 4.0, {gateEv(1.13, fx, true), gateEv(2.37, fx, false)}, out, ref, tr);
		int64_t on = (int64_t) (1.13 * SR), off = (int64_t) (2.37 * SR);
		int64_t settled = off + (int64_t) (0.009 * SR);
		float step = maxStep(out, 0, out.size() / 2);
		float during = maxDiff(out, ref, on + (int64_t) (0.05 * SR), off);
		float after = maxDiff(out, ref, settled, out.size() / 2);
		std::printf("  max step %.4f, diff during %.4f, diff after release %.6f\n", step, during, after);
		CHECK(step < CLICK, "click detected (step %.4f)", step);
		CHECK(during > 0.05f, "effect had no audible effect");
		CHECK(after == 0.f, "did not return to the flux position (diff %.6f)", after);
		CHECK(tr[on + 10] == fx && tr[off + 10] == FX_NONE, "active-fx trace wrong");
	}

	// 2. Priority: roll held, reverse pressed on top, reverse released -> back to roll, roll released -> flux.
	{
		std::printf("[priority] most recent held gate wins\n");
		std::vector<float> out, ref;
		std::vector<int> tr;
		run(sine, 4.0, {gateEv(1.0, FX_ROLL, true), gateEv(1.5, FX_REVERSE, true), gateEv(2.0, FX_REVERSE, false), gateEv(2.5, FX_ROLL, false)}, out, ref, tr);
		CHECK(tr[(int64_t) (1.2 * SR)] == FX_ROLL, "expected roll");
		CHECK(tr[(int64_t) (1.7 * SR)] == FX_REVERSE, "expected reverse");
		CHECK(tr[(int64_t) (2.2 * SR)] == FX_ROLL, "expected fallback to roll");
		CHECK(tr[(int64_t) (2.7 * SR)] == FX_NONE, "expected none");
		float after = maxDiff(out, ref, (int64_t) (2.51 * SR), out.size() / 2);
		float step = maxStep(out, 0, out.size() / 2);
		std::printf("  max step %.4f, diff after release %.6f\n", step, after);
		CHECK(after == 0.f, "no flux return after stacked effects");
		CHECK(step < CLICK, "click detected (step %.4f)", step);
	}

	// 3. Seek cancels effects and lands exactly; held gate does not re-engage until re-triggered.
	{
		std::printf("[seek] cancels effects, crossfades\n");
		Sample groove = makeSine(10.0, 220.0);
		std::vector<float> out, ref;
		std::vector<int> tr;
		run(groove, 3.0, {gateEv(0.5, FX_ROLL, true), {1.0, [](Lane& l, double& t) { l.seek(t, 5.0); t = 5.0; }}}, out, ref, tr);
		CHECK(tr[(int64_t) (0.7 * SR)] == FX_ROLL, "expected roll before seek");
		CHECK(tr[(int64_t) (1.5 * SR)] == FX_NONE, "seek should cancel the roll even though its gate is held");
		float step = maxStep(out, 0, out.size() / 2);
		std::printf("  max step %.4f\n", step);
		CHECK(step < CLICK, "click on seek (step %.4f)", step);
	}

	// 4. Roll length is grid-quantized: the loop repeats with period == len.
	{
		std::printf("[roll] period matches grid length\n");
		std::vector<float> out, ref;
		std::vector<int> tr;
		run(sine, 3.0, {gateEv(1.0, FX_ROLL, true, 0.25)}, out, ref, tr); // 1/16 note = 0.125 s
		int64_t p = (int64_t) (0.125 * SR);
		int64_t a = (int64_t) (1.3 * SR);
		float d = 0;
		for (int64_t i = a; i < a + 2000; i++)
			d = std::max(d, std::fabs(out[2 * i] - out[2 * (i + p)]));
		std::printf("  periodicity error %.6f\n", d);
		CHECK(d < 1e-4f, "roll not periodic at 1/16");
	}

	// 5. MIX: 0 = only the plain stem (bit-identical to the reference even while effects are held),
	// 0.5 = audible blend, and either way an exact Flux return with no clicks, including across a seek.
	for (int fx = 0; fx < NUM_FX; fx++) {
		std::printf("[mix %s] dry-only and half blend\n", FX_NAMES[fx]);
		std::vector<float> out, ref, full;
		std::vector<int> tr;
		std::vector<Event> evs = {gateEv(1.13, fx, true), gateEv(2.37, fx, false)};
		int64_t on = (int64_t) (1.13 * SR), off = (int64_t) (2.37 * SR), settled = off + (int64_t) (0.009 * SR);
		run(sine, 4.0, evs, out, ref, tr, 0.f);
		float d0 = maxDiff(out, ref, 0, out.size() / 2);
		CHECK(d0 == 0.f, "mix 0 should equal the plain stem (diff %.6f)", d0);
		CHECK(tr[on + 10] == fx, "effect should still engage at mix 0");
		run(sine, 4.0, evs, full, ref, tr, 1.f);
		run(sine, 4.0, evs, out, ref, tr, 0.5f);
		float step = maxStep(out, 0, out.size() / 2);
		float vsRef = maxDiff(out, ref, on + (int64_t) (0.05 * SR), off);
		float vsFull = maxDiff(out, full, on + (int64_t) (0.05 * SR), off);
		float after = maxDiff(out, ref, settled, out.size() / 2);
		std::printf("  max step %.4f, diff vs dry %.4f, vs full wet %.4f, after release %.6f\n", step, vsRef, vsFull, after);
		CHECK(step < CLICK, "click detected (step %.4f)", step);
		CHECK(vsRef > 0.02f && vsFull > 0.02f, "half mix is not a blend");
		CHECK(after == 0.f, "no flux return at mix 0.5 (diff %.6f)", after);
	}
	for (float mix : {0.f, 0.5f}) {
		std::printf("[mix %.1f] seek while an effect is held\n", mix);
		Sample tone = makeSine(10.0, 220.0);
		std::vector<float> out, ref;
		std::vector<int> tr;
		run(tone, 3.0, {gateEv(0.5, FX_REVERSE, true), {1.0, [](Lane& l, double& t) { l.seek(t, 5.0); t = 5.0; }}}, out, ref, tr, mix);
		float step = maxStep(out, 0, out.size() / 2);
		std::printf("  max step %.4f\n", step);
		CHECK(step < CLICK, "click on seek (step %.4f)", step);
	}

	// 8. Chained units, simulated like Rack's expander messages (one frame late per hop). Unit 2 follows the
	// leader sample-exactly; unit 3 lags a sample only on events and is exact once its crossfade ends. The loop
	// point is the longest stem in the whole chain, a press on a follower drives the leader, and a unit that
	// loses its leader stops.
	{
		std::printf("[chain] three units\n");
		const int U = 3;
		Sample shortS = sine, longS = sine;
		shortS.frames = (int64_t) (2.5 * SR);
		longS.frames = (int64_t) (3.0 * SR);
		const Sample* stems[U] = {&shortS, &shortS, &longS};
		Lane lanes[U];
		Transport tr[U];
		ChainDown down[U]; // down[u]: what unit u received from its left
		ChainUp up[U];     // up[u]: what unit u received from its right
		for (int u = 0; u < U; u++) {
			tr[u].lanes = &lanes[u];
			tr[u].numLanes = 1;
		}
		const Grid g = G();
		const float dxf = 1.f / (0.008f * SR), ramp = 1.f / (0.005f * SR);
		auto at = [](double s) { return (int64_t) (s * SR); };
		const int64_t n = at(7.0), detach = at(5.0);
		std::vector<float> out[U];
		for (int u = 0; u < U; u++)
			out[u].assign(n, 0.f);
		std::vector<double> leaderT(n);
		std::vector<int64_t> events; // leader frames whose end changed the transport
		for (int64_t f = 0; f < n; f++) {
			ChainDown nd[U];
			ChainUp nu[U];
			for (int u = 0; u < U; u++) {
				bool linked = u > 0 && down[u].frame == f - 1 && down[u].unit + 1 < MAX_UNITS && !(u == 2 && f >= detach);
				const ChainUp* fr = u + 1 < U && up[u].frame == f - 1 && up[u].following ? &up[u] : nullptr;
				double tail = std::max(stems[u]->duration(), fr ? fr->chainMax : 0.0);
				double chainMax = linked ? down[u].chainMax : tail;
				if (linked)
					tr[u].follow(down[u]);
				else
					tr[u].unfollow();
				bool play = (u == 0 && f == at(0.1)) || (u == 1 && f == at(6.0));
				bool seek = u == 2 && f == at(2.0); // pressed on unit 3, passed up two hops
				float seekFrac = 0.25f;
				if (fr) {
					play = play || fr->play;
					if (fr->seek && !seek) {
						seek = true;
						seekFrac = fr->seekFrac;
					}
				}
				if (u == 1 && (f == at(1.0) || f == at(1.5)))
					lanes[1].setGate(FX_ROLL, f == at(1.0), tr[1].t, g, 0.5);
				tr[u].rampGain(ramp);
				float l, r;
				lanes[u].render(stems[u], tr[u].t, g, dxf, l, r, 1.f);
				out[u][f] = l * tr[u].runGain;
				if (u == 0)
					leaderT[f] = tr[0].t;
				uint32_t seq0 = tr[u].seekSeq;
				bool playing0 = tr[u].playing;
				tr[u].advance(SR, chainMax, true);
				if (!linked)
					tr[u].control(play, false, seek, seekFrac, chainMax);
				if (u == 0 && (tr[0].seekSeq != seq0 || tr[0].playing != playing0))
					events.push_back(f);
				if (u + 1 < U) {
					ChainDown& m = nd[u + 1];
					m.frame = f;
					m.unit = linked ? down[u].unit + 1 : 0;
					m.t = tr[u].t;
					m.seekSeq = tr[u].seekSeq;
					m.playing = tr[u].playing;
					m.speed = tr[u].speed;
					m.beatLen = g.beatLen;
					m.offset = g.offset;
					m.chainMax = chainMax;
				}
				if (u > 0) {
					ChainUp& m = nu[u - 1];
					m.frame = f;
					m.following = linked;
					m.chainMax = tail;
					m.play = linked && play;
					m.seek = linked && seek;
					m.seekFrac = seekFrac;
				}
			}
			for (int u = 0; u < U; u++) {
				down[u] = nd[u];
				up[u] = nu[u];
			}
		}
		auto nearEvent = [&](int64_t f) {
			for (int64_t e : events)
				if (f > e && f <= e + at(0.01))
					return true;
			return false;
		};
		float d2 = 0.f, d3 = 0.f, tailAfterDetach = 0.f, leaderAfterStop = 0.f;
		double tMax = 0.0;
		int64_t compared3 = 0;
		for (int64_t f = 0; f < n; f++) {
			tMax = std::max(tMax, leaderT[f]);
			if (f < at(1.0) || f > at(1.509))
				d2 = std::max(d2, std::fabs(out[1][f] - out[0][f]));
			if (f < detach && leaderT[f] < 2.49 && !nearEvent(f)) {
				d3 = std::max(d3, std::fabs(out[2][f] - out[0][f]));
				compared3++;
			}
			if (f > detach + at(0.01))
				tailAfterDetach = std::max(tailAfterDetach, std::fabs(out[2][f]));
			if (f > at(6.02))
				leaderAfterStop = std::max(leaderAfterStop, std::fabs(out[0][f]));
		}
		float step = 0.f;
		for (int u = 0; u < U; u++)
			for (int64_t f = 1; f < n; f++)
				step = std::max(step, std::fabs(out[u][f] - out[u][f - 1]));
		double seekLanded = leaderT[at(2.0) + 10];
		std::printf("  unit 2 vs leader %.6f, unit 3 vs leader %.6f (%lld frames), max t %.4f, seek -> %.4f, max step %.4f, %d events\n",
			d2, d3, (long long) compared3, tMax, seekLanded, step, (int) events.size());
		CHECK(d2 == 0.f, "unit 2 is not sample-exact with the leader (diff %.6f)", d2);
		CHECK(d3 == 0.f && compared3 > at(2.0), "unit 3 does not match the leader away from events (diff %.6f)", d3);
		CHECK(tMax > 2.9 && tMax < 3.0 + 2 / SR, "loop point is not the chain's longest stem (max t %.4f)", tMax);
		CHECK(std::fabs(seekLanded - (0.75 + 8 / SR)) < 0.001, "seek from unit 3 did not reach the leader (t %.4f)", seekLanded);
		CHECK(tailAfterDetach == 0.f && !tr[2].playing, "detached unit kept playing");
		CHECK(leaderAfterStop == 0.f && !tr[0].playing, "play press on unit 2 did not stop the chain");
		CHECK(step < CLICK, "click in chain (step %.4f)", step);
	}

	// 6. WAV decode round trip.
	{
		std::printf("[wav] decode round trip\n");
		Sample groove = makeGroove(16.0);
		drwav_data_format fmt = {};
		fmt.container = drwav_container_riff;
		fmt.format = DR_WAVE_FORMAT_PCM;
		fmt.channels = 2;
		fmt.sampleRate = 44100;
		fmt.bitsPerSample = 16;
		drwav w;
		drwav_init_file_write(&w, "tests/out/groove_src.wav", &fmt, NULL);
		drwav_write_pcm_frames(&w, groove.frames, groove.data.data());
		drwav_uninit(&w);
		FILE* f = std::fopen("tests/out/groove_src.wav", "rb");
		std::fseek(f, 0, SEEK_END);
		long sz = std::ftell(f);
		std::fseek(f, 0, SEEK_SET);
		std::vector<uint8_t> bytes(sz);
		std::fread(bytes.data(), 1, sz, f);
		std::fclose(f);
		std::string err;
		Sample* s = decodeWav(bytes.data(), bytes.size(), &err);
		CHECK(s && s->frames == groove.frames && s->sampleRate == 44100.0 && s->data == groove.data, "round trip mismatch");

		// 7. Listening demos: each effect on the groove, engaged on beat 9 for 2 beats.
		if (s) {
			for (int fx = 0; fx < NUM_FX; fx++) {
				std::vector<float> out, ref;
				std::vector<int> tr;
				std::vector<Event> evs;
				// Three hits: 1 beat, 2 beats, 1 beat, at 1/16 length (0.25 beat) for roll/stutter, 1 beat for stop.
				double lb = fx == FX_STOP ? 1.0 : 0.25;
				double hits[3][2] = {{4.0, 4.5}, {6.0, 7.0}, {9.75, 10.25}};
				for (auto& h : hits) {
					evs.push_back(gateEv(h[0], fx, true, lb));
					evs.push_back(gateEv(h[1], fx, false, lb));
				}
				run(*s, 12.0, evs, out, ref, tr);
				char path[256];
				std::snprintf(path, sizeof(path), "tests/out/demo_%s.wav", FX_NAMES[fx]);
				writeWav(path, out);
			}
			std::vector<float> out, ref;
			std::vector<int> tr;
			run(*s, 12.0, {}, out, ref, tr);
			writeWav("tests/out/demo_dry.wav", ref);
		}
		delete s;
	}

	std::printf(failures ? "\n%d FAILURE(S)\n" : "\nALL TESTS PASSED\n", failures);
	return failures ? 1 : 0;
}
