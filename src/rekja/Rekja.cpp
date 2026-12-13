#include "plugin.hpp"
#include "common/Brand.hpp"
#include "RekjaSkin.hpp"
#include "ScanEngine.hpp"
#include "ImageDecode.hpp"
#include "tracker/FluxEngine.hpp" // ClockTracker
#include <osdialog.h>
#include <atomic>
#include <thread>

// Rekja: load an image; a scan line sweeps across it and every edge it crosses becomes a voice (V/oct from the
// crossing's height, gate while the line is under the scan, trigger when a new line arrives). The topmost crossing
// also drives the mono TOP LINE outputs. Engine (Rack-free): ScanEngine.hpp, tests in tests/rekja/.
// Panel: design/rekja/Rekja.skin.json (edit it in rack-skin-editor), 37 HP. Its enums, config calls, control
// placement, theme and labels are generated into RekjaSkin.hpp:
//   node tools/gen_skin.mjs design/rekja/Rekja.skin.json
// Enum order is patch-file order. The editor appends new entries and gen_skin refuses to change published ones.

using namespace scan;

static const int MAX_DIM = 640; // working resolution: the image's longer side is box-downscaled to at most this
static const int PPQN_VALUES[] = {1, 2, 4, 8, 24};
static const char* const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// One image at one SENS setting: both scenes, the colour preview and the grey image they came from (so SENS can
// rebuild without decoding the file again). Immutable once handed to the audio thread.
struct ScanImage {
	ScanSet set;
	Rgba preview;
	Gray gray;
	float sens = 0.5f;
	std::string path, name;
	uint32_t serial = 0; // new for every build: the screen re-uploads its texture when it changes
	bool empty() const { return preview.w == 0; }
};

static std::atomic<uint32_t> nextSerial{1};

static ScanImage* buildImage(Gray gray, Rgba preview, float sens, const std::string& path) {
	ScanImage* im = new ScanImage;
	SceneParams sp;
	sp.edge = edgeForSens(sens);
	buildScanSet(im->set, gray, sp);
	im->gray = std::move(gray);
	im->preview = std::move(preview);
	im->sens = sens;
	im->path = path;
	im->name = system::getFilename(path);
	im->serial = nextSerial++;
	return im;
}

struct Rekja;
static bool clockMode(Module* m);

// RATE: seconds per scan when free running; beats per scan (powers of two) when a clock is patched.
struct RateQuantity : ParamQuantity {
	std::string getDisplayValueString() override {
		const float v = getValue();
		if (clockMode(module)) {
			const double beats = std::pow(2.0, std::round(v));
			return beats < 1.0 ? string::f("1/%d", (int) std::round(1.0 / beats)) : string::f("%g", beats);
		}
		return string::f("%.3g", std::pow(2.0, v));
	}
	std::string getUnit() override {
		if (!clockMode(module))
			return " s";
		return std::round(getValue()) == 0.f ? " beat" : " beats";
	}
};

// GRID: steps per scan; with a clock, also the note value of a step (the scan is a whole number of beats).
static double clockBeats(Module* m);
struct GridQuantity : SwitchQuantity {
	std::string getDisplayValueString() override {
		const int steps = GRID_STEPS[clamp((int) std::round(getValue()), 0, NUM_GRID - 1)];
		std::string s = SwitchQuantity::getDisplayValueString();
		const double beats = clockBeats(module);
		if (steps <= 0 || beats <= 0.0)
			return s;
		const double stepBeats = beats / steps;
		const double recip = 4.0 / stepBeats; // steps per whole note
		const long n = std::lround(recip);
		auto pow2 = [](long v) { return v > 0 && (v & (v - 1)) == 0; };
		std::string note;
		if (n >= 1 && std::fabs(recip - n) < 1e-6 && pow2(n))
			note = string::f("1/%ld", n);
		else if (n >= 3 && std::fabs(recip - n) < 1e-6 && n % 3 == 0 && pow2(n / 3 * 2))
			note = string::f("1/%ldT", n / 3 * 2);
		else if (stepBeats >= 4.0 && std::fabs(stepBeats / 4.0 - std::round(stepBeats / 4.0)) < 1e-6)
			note = string::f("%g bar%s", stepBeats / 4.0, stepBeats > 4.0 ? "s" : "");
		else
			note = string::f("%g beats", stepBeats);
		return s + " (" + note + ")";
	}
};

struct Rekja : Module, RekjaSkin {
	enum LoadState { LOAD_IDLE, LOAD_BUSY, LOAD_ERROR };

	// Image hand-off: worker thread -> pending -> (audio thread) current -> garbage -> (UI thread) delete.
	// The audio thread never allocates or frees image memory.
	std::atomic<ScanImage*> current{nullptr};
	std::atomic<ScanImage*> pending{nullptr};
	std::atomic<ScanImage*> garbage{nullptr};
	std::atomic<int> loadState{LOAD_IDLE};
	std::atomic<bool> workerDone{true};
	std::thread worker;
	std::string path; // UI thread only

	Scanner scanner;
	const ScanImage* playingImage = nullptr; // audio thread's last seen current
	int lastDir = -1;
	tapejam::ClockTracker clock;
	dsp::SchmittTrigger playIn, resetIn;
	dsp::BooleanTrigger resetBtn;
	dsp::PulseGenerator trigPulse[Voices::MAX_CH], topPulse, eocPulse;
	Restrike restrike[Voices::MAX_CH], topRestrike; // RETRIG
	Restrike chordRestrike;                         // CHORD: strikes of the chord as a whole
	Strum strum;
	int lastStep = -1;                              // GRID step of the previous sample (-1: grid off)
	double phase = 0.0;  // scan progress 0..1 (free running or clocked)
	int64_t pulses = -1; // clock edges since reset; the first edge after a reset is pulse 0
	float lastProgress = 0.f;
	dsp::ClockDivider uiDivider;

	// Saved in the patch.
	int numVoices = 8;
	int scale = 1; // index into SCALES (Major)
	int root = 0;  // semitones above C
	int ppqn = 1;
	bool showImage = true;
	bool showLines = true;
	int chordOctave = -1; // CHORD: octaves from the top line note

	// Read by the UI (benign races on plain values).
	float dispProgress = 0.f;
	int dispDir = 0;
	bool dispClock = false;
	double dispBpm = 120.0;
	int dispChannels = 8;
	int dispSteps = 0;
	int dispChordTones = 0;               // CHORD on: tones in dispChord (semitones above C = 0 V)
	int dispChord[Strum::MAX_TONES] = {};
	bool dispChordGate = false;
	float dispY[Voices::MAX_CH] = {};
	bool dispGate[Voices::MAX_CH] = {};
	float dispTopY = 0.f;
	bool dispTopGate = false;

	Rekja() {
		configure(this);
		configParam<RateQuantity>(RATE_PARAM, -2.f, 7.f, 3.f, "Rate (scan length)");
		configSwitch<GridQuantity>(GRID_PARAM, 0.f, (float) (NUM_GRID - 1), 0.f, "Grid (steps per scan)",
			{"Off", "2", "3", "4", "6", "8", "12", "16", "24", "32", "48", "64"});
		uiDivider.setDivision(256);
	}

	~Rekja() {
		if (worker.joinable())
			worker.join();
		delete current.exchange(nullptr);
		delete pending.exchange(nullptr);
		delete garbage.exchange(nullptr);
	}

	bool clockOk() { return inputs[CLOCK_INPUT].isConnected() && clock.valid; }

	// UI thread: wait for a running build to finish.
	void joinWorker() {
		if (worker.joinable())
			worker.join();
	}

	// UI thread. Empty path clears the image.
	void loadImage(const std::string& p) {
		joinWorker();
		path = p;
		if (p.empty()) {
			delete pending.exchange(new ScanImage);
			loadState = LOAD_IDLE;
			return;
		}
		const float sens = params[SENS_PARAM].getValue();
		loadState = LOAD_BUSY;
		workerDone = false;
		worker = std::thread([this, p, sens]() {
			ScanImage* im = nullptr;
			try {
				std::vector<uint8_t> bytes = system::readFile(p);
				Rgba rgba;
				std::string err;
				if (decodeImage(bytes.data(), bytes.size(), rgba, &err) && rgba.w > 0 && rgba.h > 0) {
					Gray g = toGray(rgba.px.data(), rgba.w, rgba.h, 4, MAX_DIM);
					im = buildImage(std::move(g), shrinkRgba(rgba, MAX_DIM), sens, p);
				}
				else
					WARN("Ljomi Rekja: could not decode %s: %s", p.c_str(), err.c_str());
			}
			catch (...) {
			}
			if (im) {
				delete pending.exchange(im);
				loadState = LOAD_IDLE;
			}
			else {
				WARN("Ljomi Rekja: could not load %s", p.c_str());
				loadState = LOAD_ERROR;
			}
			workerDone = true;
		});
	}

	// UI thread: rebuild the scenes of the current image for a new SENS value.
	void rebuild(float sens) {
		const ScanImage* cur = current.load();
		if (!cur || cur->empty())
			return;
		joinWorker();
		Gray g = cur->gray;
		Rgba pv = cur->preview;
		std::string p = cur->path;
		workerDone = false;
		worker = std::thread([this, g, pv, sens, p]() mutable {
			delete pending.exchange(buildImage(std::move(g), std::move(pv), sens, p));
			workerDone = true;
		});
	}

	// UI thread: free images the audio thread has swapped out.
	void collectGarbage() {
		delete garbage.exchange(nullptr);
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		loadImage("");
		phase = 0.0;
		pulses = -1;
		numVoices = 8;
		scale = 1;
		root = 0;
		ppqn = 1;
		showImage = showLines = true;
		chordOctave = -1;
	}

	void process(const ProcessArgs& args) override {
		const float sr = args.sampleRate;

		// Take a new image (only once the UI has collected the previous one).
		if (!garbage.load(std::memory_order_acquire)) {
			ScanImage* p = pending.exchange(nullptr, std::memory_order_acq_rel);
			if (p) {
				garbage.store(current.load(std::memory_order_relaxed), std::memory_order_release);
				current.store(p, std::memory_order_release);
			}
		}
		const ScanImage* img = current.load(std::memory_order_relaxed);
		const int dir = clamp((int) std::round(params[DIR_PARAM].getValue()), 0, NUM_DIRS - 1);
		if (img != playingImage || dir != lastDir) {
			scanner.clear(); // line ids belong to one scene
			playingImage = img;
			lastDir = dir;
		}
		scanner.setChannels(numVoices);

		// Transport. PLAY is a latching button; a trigger at PLAY toggles it.
		bool playOn = params[PLAY_PARAM].getValue() > 0.5f;
		if (playIn.process(inputs[PLAY_INPUT].getVoltage(), 0.1f, 1.f)) {
			playOn = !playOn;
			params[PLAY_PARAM].setValue(playOn ? 1.f : 0.f);
		}
		bool rst = resetBtn.process(params[RESET_PARAM].getValue() > 0.f);
		if (resetIn.process(inputs[RESET_INPUT].getVoltage(), 0.1f, 1.f))
			rst = true;
		if (rst) {
			phase = 0.0;
			pulses = -1;
		}

		bool edge = false;
		if (inputs[CLOCK_INPUT].isConnected())
			edge = clock.process(inputs[CLOCK_INPUT].getVoltage(), sr, ppqn);
		else if (clock.seenEdge)
			clock.reset();
		const bool clocked = clockOk();

		// Scan position. PHASE (0-10 V = one scan) overrides the clock and RATE.
		const float rate = params[RATE_PARAM].getValue();
		bool eoc = false;
		float progress;
		if (inputs[PHASE_INPUT].isConnected()) {
			float v = inputs[PHASE_INPUT].getVoltage() / 10.f;
			progress = v - std::floor(v);
			if (playOn && lastProgress - progress > 0.5f)
				eoc = true; // wrapped forwards
		}
		else {
			if (playOn) {
				if (clocked) {
					// Run at the clock's tempo and line up with the pulse count on every edge.
					const double beats = std::pow(2.0, std::round(rate));
					phase += clock.bpm / 60.0 / beats / sr;
					if (edge) {
						pulses++;
						const double perScan = beats * ppqn;
						const double target = std::fmod((double) pulses, perScan) / perScan;
						if (target < phase - 0.5) {
							phase = target; // crossed the end of the scan
							eoc = true;
						}
						else if (target <= phase + 0.5)
							phase = target;
						// else: already wrapped a moment early; the next edge lines up
					}
				}
				else
					phase += 1.0 / (std::pow(2.0, (double) rate) * sr);
				if (phase >= 1.0) {
					phase -= std::floor(phase);
					eoc = true;
				}
			}
			progress = (float) phase;
		}
		lastProgress = progress;

		// GRID: the image is read at the start of each step, so voices hold within a step.
		const int steps = GRID_STEPS[clamp((int) std::round(params[GRID_PARAM].getValue()), 0, NUM_GRID - 1)];
		const int step = gridStep(progress, steps);
		const bool stepEdge = step >= 0 && step != lastStep;
		lastStep = step;

		// Crossings -> voices.
		const scan::Scene* scene = (img && !img->empty()) ? &img->set.scene(dir) : nullptr;
		const float merge = params[MERGE_PARAM].getValue() * 0.01f;
		scanner.process(scene, ScanSet::sceneX(dir, gridProgress(progress, steps)), playOn, merge);

		const float range = params[RANGE_PARAM].getValue();
		const float offset = params[OFFSET_PARAM].getValue();
		const bool quant = params[QUANT_PARAM].getValue() > 0.5f;
		const uint16_t mask = SCALES[clamp(scale, 0, NUM_SCALES - 1)].mask;
		auto pitch = [&](float y) {
			const float v = pitchOf(y, range, offset);
			return quant ? quantize(v, mask, root) : v;
		};

		const int retrig = clamp((int) std::round(params[RETRIG_PARAM].getValue()), 0, NUM_RETRIG - 1);
		const int gap = std::max(1, (int) std::round(1e-3f * sr)); // a re-strike holds the gate low for 1 ms

		// Poly voices (their strikes are tracked even while CHORD replaces them at the jacks).
		const Voices& vo = scanner.voices;
		float polyV[Voices::MAX_CH];
		for (int ch = 0; ch < vo.channels; ch++) {
			polyV[ch] = pitch(vo.y[ch]);
			restrike[ch].process(vo.gate[ch], vo.trig[ch], polyV[ch], stepEdge, retrig, gap);
		}

		// CHORD: a diatonic chord on the top line note (snapped to the scale even with QUANT off), chordOctave
		// octaves away, struck as a whole under RETRIG and strummed by STRUM.
		const int chordType = clamp((int) std::round(params[CHORD_PARAM].getValue()), 0, NUM_CHORDS - 1);
		float tones[Strum::MAX_TONES];
		int tonesN = 0;
		if (chordType > 0) {
			const float rootV = quantize(pitchOf(scanner.topY, range, offset), mask, root) + chordOctave;
			chordRestrike.process(scanner.topGate, scanner.topTrig, rootV, stepEdge, retrig, gap);
			tonesN = buildChord(rootV, chordType, mask, root, tones);
			const int strumSamples = (int) std::round(params[STRUM_PARAM].getValue() * 1e-3f * sr);
			strum.process(chordRestrike.gate, chordRestrike.trig, tonesN, strumSamples);
		}
		else
			chordRestrike.process(false, false, 0.f, false, retrig, gap);

		const int nch = chordType > 0 ? tonesN : vo.channels;
		outputs[VOCT_OUTPUT].setChannels(nch);
		outputs[GATE_OUTPUT].setChannels(nch);
		outputs[TRIG_OUTPUT].setChannels(nch);
		for (int ch = 0; ch < nch; ch++) {
			const bool chord = chordType > 0;
			const float v = chord ? tones[ch] : polyV[ch];
			const bool gate = chord ? strum.gate[ch] : restrike[ch].gate;
			if (chord ? strum.trig[ch] : restrike[ch].trig)
				trigPulse[ch].trigger(1e-3f);
			outputs[VOCT_OUTPUT].setVoltage(v, ch);
			outputs[GATE_OUTPUT].setVoltage(gate ? 10.f : 0.f, ch);
			outputs[TRIG_OUTPUT].setVoltage(trigPulse[ch].process(args.sampleTime) ? 10.f : 0.f, ch);
		}
		const float topV = pitch(scanner.topY);
		topRestrike.process(scanner.topGate, scanner.topTrig, topV, stepEdge, retrig, gap);
		if (topRestrike.trig)
			topPulse.trigger(1e-3f);
		if (eoc)
			eocPulse.trigger(1e-3f);
		outputs[TOP_VOCT_OUTPUT].setVoltage(topV);
		outputs[TOP_GATE_OUTPUT].setVoltage(topRestrike.gate ? 10.f : 0.f);
		outputs[TOP_TRIG_OUTPUT].setVoltage(topPulse.process(args.sampleTime) ? 10.f : 0.f);
		outputs[POS_OUTPUT].setVoltage(10.f * progress);
		outputs[EOC_OUTPUT].setVoltage(eocPulse.process(args.sampleTime) ? 10.f : 0.f);

		if (uiDivider.process()) {
			dispProgress = progress;
			dispDir = dir;
			dispClock = clocked;
			dispBpm = clock.bpm;
			dispChannels = vo.channels;
			dispSteps = steps;
			for (int ch = 0; ch < Voices::MAX_CH; ch++) {
				dispY[ch] = vo.y[ch];
				dispGate[ch] = chordType == 0 && ch < vo.channels && vo.gate[ch];
			}
			dispChordTones = tonesN;
			for (int k = 0; k < tonesN; k++)
				dispChord[k] = (int) std::lround(tones[k] * 12.f);
			dispChordGate = chordType > 0 && chordRestrike.gate;
			dispTopY = scanner.topY;
			dispTopGate = scanner.topGate;
		}
	}

	json_t* dataToJson() override {
		json_t* root_ = json_object();
		json_object_set_new(root_, "image", json_string(path.c_str()));
		json_object_set_new(root_, "voices", json_integer(numVoices));
		json_object_set_new(root_, "scale", json_string(SCALES[clamp(scale, 0, NUM_SCALES - 1)].name));
		json_object_set_new(root_, "root", json_integer(root));
		json_object_set_new(root_, "ppqn", json_integer(ppqn));
		json_object_set_new(root_, "showImage", json_boolean(showImage));
		json_object_set_new(root_, "showLines", json_boolean(showLines));
		json_object_set_new(root_, "chordOctave", json_integer(chordOctave));
		return root_;
	}

	void dataFromJson(json_t* root_) override {
		if (json_t* j = json_object_get(root_, "voices"))
			numVoices = clamp((int) json_integer_value(j), 1, (int) Voices::MAX_CH);
		if (json_t* j = json_object_get(root_, "scale")) {
			const char* s = json_string_value(j);
			for (int k = 0; s && k < NUM_SCALES; k++)
				if (std::string(s) == SCALES[k].name)
					scale = k;
		}
		if (json_t* j = json_object_get(root_, "root"))
			root = clamp((int) json_integer_value(j), 0, 11);
		if (json_t* j = json_object_get(root_, "ppqn"))
			ppqn = std::max(1, (int) json_integer_value(j));
		if (json_t* j = json_object_get(root_, "showImage"))
			showImage = json_boolean_value(j);
		if (json_t* j = json_object_get(root_, "showLines"))
			showLines = json_boolean_value(j);
		if (json_t* j = json_object_get(root_, "chordOctave"))
			chordOctave = clamp((int) json_integer_value(j), -3, 3);
		if (json_t* j = json_object_get(root_, "image")) {
			const char* s = json_string_value(j);
			if (s && *s)
				loadImage(s);
		}
	}
};

static bool clockMode(Module* m) {
	Rekja* r = dynamic_cast<Rekja*>(m);
	return r && r->dispClock;
}

// Beats per scan while a clock runs (and PHASE doesn't override it); 0 otherwise.
static double clockBeats(Module* m) {
	Rekja* r = dynamic_cast<Rekja*>(m);
	if (!r || !r->dispClock || r->inputs[Rekja::PHASE_INPUT].isConnected())
		return 0.0;
	return std::pow(2.0, std::round(r->params[Rekja::RATE_PARAM].getValue()));
}

// ---------------------------------------------------------------- UI

static std::string lastImageDir;

static void openImageDialog(Rekja* m) {
	osdialog_filters* filters = osdialog_filters_parse("Images:png,jpg,jpeg,bmp,gif,tga");
	char* p = osdialog_file(OSDIALOG_OPEN, lastImageDir.empty() ? NULL : lastImageDir.c_str(), NULL, filters);
	osdialog_filters_free(filters);
	if (!p)
		return;
	std::string path = p;
	std::free(p);
	lastImageDir = system::getDirectory(path);
	m->loadImage(path);
}

namespace { // UI types local to this file

static NVGcolor voiceColor(int ch) {
	// Golden-ratio hues, as in the test renders.
	float h = std::fmod(ch * 0.61803f, 1.f);
	return nvgHSL(h, 0.75f, 0.62f);
}

// The image, its edge lines, the scan bar and a dot per sounding voice. Click to load an image.
struct ScanDisplay : Widget {
	Rekja* module = nullptr;
	int texture = -1;
	uint32_t textureSerial = 0;

	~ScanDisplay() {
		if (texture >= 0 && APP && APP->window && APP->window->vg)
			nvgDeleteImage(APP->window->vg, texture);
	}

	void draw(const DrawArgs& args) override {
		brand::screen(args.vg, box.size);
	}

	void message(NVGcontext* vg, const char* s, NVGcolor col) {
		auto font = RekjaTheme::textFont();
		if (!font)
			return;
		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, 13.f);
		nvgFillColor(vg, col);
		nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
		nvgText(vg, box.size.x / 2, box.size.y / 2, s, NULL);
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return Widget::drawLayer(args, layer);
		NVGcontext* vg = args.vg;
		const ScanImage* im = module ? module->current.load() : nullptr;
		const int state = module ? module->loadState.load() : Rekja::LOAD_IDLE;

		if (!im || im->empty()) {
			if (state == Rekja::LOAD_BUSY)
				message(vg, "loading...", brand::dim());
			else if (state == Rekja::LOAD_ERROR)
				message(vg, "could not load that image", nvgRGB(0xff, 0x55, 0x55));
			else if (module)
				message(vg, "click to load an image", brand::dim());
			else
				message(vg, "R E K J A", brand::dim());
			return Widget::drawLayer(args, layer);
		}

		// Image fitted inside the screen, aspect kept.
		const float pad = 3.f;
		const float W = box.size.x - 2 * pad, H = box.size.y - 2 * pad;
		const float iw = (float) im->preview.w, ih = (float) im->preview.h;
		const float k = std::min(W / iw, H / ih);
		const float dw = iw * k, dh = ih * k;
		const float ox = pad + (W - dw) / 2, oy = pad + (H - dh) / 2;

		if (im->serial != textureSerial) {
			if (texture >= 0)
				nvgDeleteImage(vg, texture);
			texture = nvgCreateImageRGBA(vg, im->preview.w, im->preview.h, 0, im->preview.px.data());
			textureSerial = im->serial;
		}
		if (module->showImage && texture >= 0) {
			NVGpaint p = nvgImagePattern(vg, ox, oy, dw, dh, 0.f, texture, 0.45f);
			nvgBeginPath(vg);
			nvgRect(vg, ox, oy, dw, dh);
			nvgFillPaint(vg, p);
			nvgFill(vg);
		}

		if (module->showLines) {
			nvgBeginPath(vg);
			for (const Polyline& l : im->set.across.lines) {
				for (size_t i = 0; i < l.pts.size(); i++) {
					const float x = ox + l.pts[i].x * dw, y = oy + l.pts[i].y * dh;
					if (i == 0)
						nvgMoveTo(vg, x, y);
					else
						nvgLineTo(vg, x, y);
				}
			}
			NVGcolor c = RekjaTheme::accent();
			c.a = 0.75f;
			nvgStrokeColor(vg, c);
			nvgStrokeWidth(vg, 1.f);
			nvgLineJoin(vg, NVG_ROUND);
			nvgStroke(vg);
		}

		// Scan bar, and where each voice is crossing it. Positions in the original image (0..1).
		const int dir = module->dispDir;
		const bool vert = ScanSet::vertical(dir);
		const bool radar = dir == DIR_RADAR;
		const float sx = ScanSet::sceneX(dir, module->dispProgress);
		// Radar: centre of the image, distances as a fraction of half its diagonal, angle clockwise from 12 o'clock.
		const float cx = ox + dw / 2, cy = oy + dh / 2, reach = 0.5f * std::hypot(dw, dh);
		auto polarToScreen = [&](float a, float r) {
			const float t = a * 2.f * (float) M_PI;
			return Vec(cx + std::sin(t) * r * reach, cy - std::cos(t) * r * reach);
		};
		auto toScreen = [&](float sceneY) {
			// across: (scan x, crossing y); down: scan runs top to bottom, crossing y' = 1 - original x;
			// radar: (angle, 1 - distance)
			if (radar)
				return polarToScreen(sx, 1.f - sceneY);
			return vert ? Vec(ox + (1.f - sceneY) * dw, oy + sx * dh) : Vec(ox + sx * dw, oy + sceneY * dh);
		};
		nvgSave(vg);
		nvgIntersectScissor(vg, ox, oy, dw, dh); // the radar's ray and spokes reach past the image's edges
		// GRID: a faint line at each step boundary.
		if (module->dispSteps > 0) {
			nvgBeginPath(vg);
			for (int j = 1; j < module->dispSteps; j++) {
				const float gx = (float) j / module->dispSteps; // symmetric, so the same for reversed scans
				if (radar) {
					const Vec e = polarToScreen(gx, 1.f);
					nvgMoveTo(vg, cx, cy);
					nvgLineTo(vg, e.x, e.y);
				}
				else if (vert) {
					nvgMoveTo(vg, ox, oy + gx * dh);
					nvgLineTo(vg, ox + dw, oy + gx * dh);
				}
				else {
					nvgMoveTo(vg, ox + gx * dw, oy);
					nvgLineTo(vg, ox + gx * dw, oy + dh);
				}
			}
			nvgStrokeColor(vg, nvgRGBA(0xff, 0xff, 0xff, 0x30));
			nvgStrokeWidth(vg, 0.8f);
			nvgStroke(vg);
		}

		nvgBeginPath(vg);
		if (radar) {
			const Vec e = polarToScreen(sx, 1.f);
			nvgMoveTo(vg, cx, cy);
			nvgLineTo(vg, e.x, e.y);
		}
		else if (vert) {
			nvgMoveTo(vg, ox, oy + sx * dh);
			nvgLineTo(vg, ox + dw, oy + sx * dh);
		}
		else {
			nvgMoveTo(vg, ox + sx * dw, oy);
			nvgLineTo(vg, ox + sx * dw, oy + dh);
		}
		nvgStrokeColor(vg, nvgRGBA(0xff, 0xff, 0xff, 0xb0));
		nvgStrokeWidth(vg, 1.2f);
		nvgStroke(vg);

		for (int ch = 0; ch < module->dispChannels; ch++) {
			if (!module->dispGate[ch])
				continue;
			const Vec p = toScreen(module->dispY[ch]);
			nvgBeginPath(vg);
			nvgCircle(vg, p.x, p.y, 2.6f);
			nvgFillColor(vg, voiceColor(ch));
			nvgFill(vg);
		}
		if (module->dispTopGate) {
			const Vec p = toScreen(module->dispTopY);
			nvgBeginPath(vg);
			nvgCircle(vg, p.x, p.y, 4.2f);
			nvgStrokeColor(vg, nvgRGB(0xff, 0xff, 0xff));
			nvgStrokeWidth(vg, 1.f);
			nvgStroke(vg);
		}
		nvgRestore(vg);

		// File name, and the clock's tempo when one is running.
		if (auto font = RekjaTheme::textFont()) {
			nvgFontFaceId(vg, font->handle);
			nvgFontSize(vg, 9.f);
			nvgFillColor(vg, nvgRGBA(0xdc, 0xeb, 0xf2, 0xa0));
			nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BOTTOM);
			nvgText(vg, pad + 2.f, box.size.y - pad - 1.f, im->name.c_str(), NULL);
			// CHORD on: the chord's notes at the top left, bright while it sounds.
			if (module->dispChordTones > 0) {
				std::string s;
				for (int k = 0; k < module->dispChordTones; k++) {
					const int n = module->dispChord[k];
					s += std::string(k ? " " : "") + NOTE_NAMES[((n % 12) + 12) % 12];
				}
				nvgFillColor(vg, module->dispChordGate ? nvgRGBA(0xdc, 0xeb, 0xf2, 0xe0) : nvgRGBA(0xdc, 0xeb, 0xf2, 0x60));
				nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
				nvgText(vg, pad + 2.f, pad + 1.f, s.c_str(), NULL);
				nvgFillColor(vg, nvgRGBA(0xdc, 0xeb, 0xf2, 0xa0));
			}
			if (module->dispClock) {
				nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_BOTTOM);
				nvgText(vg, box.size.x - pad - 2.f, box.size.y - pad - 1.f, string::f("clock %.1f BPM", module->dispBpm).c_str(), NULL);
			}
		}
		Widget::drawLayer(args, layer);
	}

	void onButton(const ButtonEvent& e) override {
		if (module && e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
			openImageDialog(module);
			e.consume(this);
			return;
		}
		Widget::onButton(e);
	}
};

} // namespace

struct RekjaWidget : ModuleWidget {
	Rekja* rmodule;
	float sensSeen = -1.f;
	double sensSince = 0.0;

	RekjaWidget(Rekja* module) : rmodule(module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Rekja.svg")));
		brand::addScrews(this);

		// Panel text from the skin (Rack's SVG renderer ignores <text>).
		RekjaSkinLabels* labels = new RekjaSkinLabels;
		labels->box.size = box.size;
		addChild(labels);

		RekjaSkin::addWidgets(this, module);
	}

	// Called by RekjaSkin::addWidgets for the screen.
	void addScanDisplay(int index, math::Rect box) {
		ScanDisplay* d = new ScanDisplay;
		d->module = rmodule;
		d->box = box;
		addChild(d);
	}

	void step() override {
		if (Rekja* m = getModule<Rekja>()) {
			m->collectGarbage();
			// SENS: rebuild the scenes once the knob has rested for 150 ms.
			const ScanImage* cur = m->current.load();
			const float s = m->params[Rekja::SENS_PARAM].getValue();
			const double now = system::getTime();
			if (s != sensSeen) {
				sensSeen = s;
				sensSince = now;
			}
			else if (cur && !cur->empty() && std::fabs(s - cur->sens) > 1e-5f && now - sensSince > 0.15 && m->workerDone && !m->pending.load())
				m->rebuild(s);
		}
		ModuleWidget::step();
	}

	void appendContextMenu(Menu* menu) override {
		Rekja* m = getModule<Rekja>();
		menu->addChild(new MenuSeparator);
		const ScanImage* cur = m->current.load();
		menu->addChild(createMenuItem("Load image...", "", [=]() { openImageDialog(m); }));
		if (cur && !cur->empty()) {
			menu->addChild(createMenuLabel(cur->name));
			menu->addChild(createMenuItem("Clear image", "", [=]() { m->loadImage(""); }));
		}
		menu->addChild(new MenuSeparator);
		std::vector<std::string> voiceLabels;
		for (int v = 1; v <= Voices::MAX_CH; v++)
			voiceLabels.push_back(string::f("%d", v));
		menu->addChild(createIndexSubmenuItem("Poly voices", voiceLabels,
			[=]() { return (size_t) (m->numVoices - 1); },
			[=](size_t k) { m->numVoices = (int) k + 1; }));
		std::vector<std::string> scaleLabels;
		for (int k = 0; k < NUM_SCALES; k++)
			scaleLabels.push_back(SCALES[k].name);
		menu->addChild(createIndexSubmenuItem("Scale (QUANT on)", scaleLabels,
			[=]() { return (size_t) m->scale; },
			[=](size_t k) { m->scale = (int) k; }));
		std::vector<std::string> rootLabels(NOTE_NAMES, NOTE_NAMES + 12);
		menu->addChild(createIndexSubmenuItem("Root", rootLabels,
			[=]() { return (size_t) m->root; },
			[=](size_t k) { m->root = (int) k; }));
		std::vector<std::string> ppqnLabels;
		for (int v : PPQN_VALUES)
			ppqnLabels.push_back(string::f("%d", v));
		menu->addChild(createIndexSubmenuItem("Clock PPQN", ppqnLabels,
			[=]() {
				for (int k = 0; k < (int) LENGTHOF(PPQN_VALUES); k++)
					if (PPQN_VALUES[k] == m->ppqn)
						return (size_t) k;
				return (size_t) 0;
			},
			[=](size_t k) { m->ppqn = PPQN_VALUES[k]; }));
		menu->addChild(createIndexSubmenuItem("Chord octave (CHORD on)", {"-3", "-2", "-1", "0", "+1", "+2", "+3"},
			[=]() { return (size_t) (m->chordOctave + 3); },
			[=](size_t k) { m->chordOctave = (int) k - 3; }));
		menu->addChild(new MenuSeparator);
		menu->addChild(createBoolPtrMenuItem("Show image", "", &m->showImage));
		menu->addChild(createBoolPtrMenuItem("Show edge lines", "", &m->showLines));
	}
};

Model* modelRekja = createModel<Rekja, RekjaWidget>("Rekja");
