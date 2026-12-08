#include "plugin.hpp"
#include "common/Brand.hpp"
#include "VolSkin.hpp"
#include "VolEngine.hpp"
#include "tracker/Chain.hpp"
#include "tracker/WavLoad.hpp"
#include <osdialog.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <thread>

// Vol: six stems in sync (as in Tracker); a gate at CV IN plays the selected effect of a random lane that is
// audible right where that effect will play. Engine: src/vol/VolEngine.hpp, tests: tests/vol/.
// Chaining as on Tracker: a Vol touching the right side of another follows its clock and becomes lanes 7-12
// (13-18 for a third). Its CV IN, THRSH and effect settings stay its own; CLOCK, PLAY and RESET are ignored.
// Panel: design/vol/Vol.skin.json (edit it in rack-skin-editor), 25 HP, regenerated into VolSkin.hpp with
//   node tools/gen_skin.mjs design/vol/Vol.skin.json
// Enum order is patch-file order. The editor appends new entries and gen_skin refuses to change published ones.

using namespace vol;
using tapejam::ChainDown;
using tapejam::ChainUp;
using tapejam::ClockTracker;
using tapejam::LENGTH_BEATS;
using tapejam::MAX_UNITS;
using tapejam::NUM_LENGTHS;
using tapejam::Transport;

static const int PPQN_VALUES[] = {1, 2, 4, 8, 24};
static const char* const FX_SHORT[NUM_FX] = {"ROLL", "REV", "STOP", "STUT"}; // indexed by tapejam::Fx

static double dclamp(double x, double lo, double hi) {
	return std::max(lo, std::min(hi, x));
}

static NVGcolor fxColor(int fx) {
	switch (fx) {
		case FX_ROLL: return VolTheme::roll();
		case FX_REVERSE: return VolTheme::rev();
		case FX_STOP: return VolTheme::stop();
		case FX_STUTTER: return VolTheme::stut();
		default: return VolTheme::dim();
	}
}

struct Vol : Module, VolSkin {
	enum LoadState { LOAD_IDLE, LOAD_BUSY, LOAD_ERROR };

	// Sample hand-off: loader thread -> pending -> (audio thread) current -> garbage -> (UI thread) delete.
	// The audio thread never allocates or frees sample memory.
	std::atomic<Stem*> current[NUM_LANES];
	std::atomic<Stem*> pending[NUM_LANES];
	std::atomic<Stem*> garbage[NUM_LANES];
	std::atomic<int> loadState[NUM_LANES];
	std::thread loaders[NUM_LANES];
	std::string paths[NUM_LANES]; // UI thread only

	Lane lanes[NUM_LANES];
	Router router;
	Transport tr; // master clock; followed from the left when chained (tracker/Chain.hpp, as on Tracker)
	Grid grid;
	// Expander message buffers: clock from the Vol on the left, chain info from the Vol on the right.
	ChainDown downMsg[2];
	ChainUp upMsg[2];
	ClockTracker clock;
	dsp::SchmittTrigger cvTrig, playIn, resetIn;
	dsp::BooleanTrigger resetBtn;
	bool gateHigh = false;
	bool wasOn[NUM_LANES][NUM_COLS] = {};
	int selCol[NUM_LANES];
	dsp::ClockDivider uiDivider;

	// Saved in the patch.
	bool loop = false;
	double bpm = 120.0; // the stems' tempo; a running clock overrides it
	int ppqn = 1;

	// Read by the UI (benign races on plain values).
	double dispT = 0.0, dispBpm = 120.0;
	bool dispClock = false;
	bool dispLoop = false;
	int dispUnit = 0; // position in a chain: 0 = leader (lanes 1-6), 1 = lanes 7-12, 2 = lanes 13-18
	int dispFx[NUM_LANES] = {};        // effect playing now
	int dispSel[NUM_LANES] = {};       // selected effect
	float dispLevel[NUM_LANES] = {};   // RMS at the read position (linear)
	double dispRead[NUM_LANES] = {};   // stem position the lane is reading (differs from dispT while an effect plays)
	bool dispEligible[NUM_LANES] = {}; // a gate now could land here
	float dispThreshold = 0.f;         // linear

	Vol() {
		configure(this);
		for (int i = 0; i < NUM_LANES; i++) {
			current[i].store(nullptr);
			pending[i].store(nullptr);
			garbage[i].store(nullptr);
			loadState[i].store(LOAD_IDLE);
			selCol[i] = -1;
			dispFx[i] = dispSel[i] = FX_NONE;
		}
		tr.lanes = lanes;
		tr.numLanes = NUM_LANES;
		uiDivider.setDivision(256);
		leftExpander.producerMessage = &downMsg[0];
		leftExpander.consumerMessage = &downMsg[1];
		rightExpander.producerMessage = &upMsg[0];
		rightExpander.consumerMessage = &upMsg[1];
		for (int i = 0; i < PARAMS_LEN; i++)
			baseParamNames[i] = paramQuantities[i]->name;
		for (int i = 0; i < INPUTS_LEN; i++)
			baseInputNames[i] = inputInfos[i]->name;
		for (int i = 0; i < OUTPUTS_LEN; i++)
			baseOutputNames[i] = outputInfos[i]->name;
	}

	// Tooltip names from the skin, renumbered for the unit's place in a chain. UI thread (widget step).
	std::string baseParamNames[PARAMS_LEN], baseInputNames[INPUTS_LEN], baseOutputNames[OUTPUTS_LEN];

	static std::string renumber(const std::string& s, int unit) {
		if (unit == 0 || s.compare(0, 5, "Lane ") != 0 || s.size() < 6 || !std::isdigit((unsigned char) s[5]))
			return s;
		size_t end = 5;
		while (end < s.size() && std::isdigit((unsigned char) s[end]))
			end++;
		return "Lane " + std::to_string(unit * NUM_LANES + std::stoi(s.substr(5, end - 5))) + s.substr(end);
	}

	void nameControls(int unit) {
		const std::string linked = unit > 0 ? " (ignored: the first Vol in the chain sets this)" : "";
		for (int i = 0; i < PARAMS_LEN; i++)
			paramQuantities[i]->name = renumber(baseParamNames[i], unit);
		for (int i = 0; i < INPUTS_LEN; i++)
			inputInfos[i]->name = renumber(baseInputNames[i], unit);
		for (int i = 0; i < OUTPUTS_LEN; i++)
			outputInfos[i]->name = renumber(baseOutputNames[i], unit);
		for (int p : {PLAY_BUTTON_PARAM, RESET_BUTTON_PARAM})
			paramQuantities[p]->name += linked;
		for (int p : {PLAY_IN_INPUT, RESET_IN_INPUT, CLOCK_IN_INPUT})
			inputInfos[p]->name += linked;
	}

	~Vol() {
		for (int i = 0; i < NUM_LANES; i++) {
			if (loaders[i].joinable())
				loaders[i].join();
			delete current[i].exchange(nullptr);
			delete pending[i].exchange(nullptr);
			delete garbage[i].exchange(nullptr);
		}
	}

	// UI thread. Empty path clears the lane.
	void loadLane(int i, const std::string& path) {
		if (loaders[i].joinable())
			loaders[i].join();
		paths[i] = path;
		if (path.empty()) {
			delete pending[i].exchange(new Stem);
			loadState[i] = LOAD_IDLE;
			return;
		}
		loadState[i] = LOAD_BUSY;
		loaders[i] = std::thread([this, i, path]() {
			Stem* st = nullptr;
			try {
				std::vector<uint8_t> bytes = system::readFile(path);
				std::string err;
				tapejam::Sample* s = bytes.empty() ? nullptr : tapejam::decodeWav(bytes.data(), bytes.size(), &err);
				if (s) {
					st = new Stem;
					static_cast<tapejam::Sample&>(*st) = std::move(*s);
					delete s;
					st->path = path;
					st->name = system::getFilename(path);
					st->analyse();
				}
			}
			catch (...) {
			}
			if (!st) {
				WARN("Ljomi Vol: could not load %s", path.c_str());
				loadState[i] = LOAD_ERROR;
				return;
			}
			delete pending[i].exchange(st);
			loadState[i] = LOAD_IDLE;
		});
	}

	// UI thread: free stems the audio thread has swapped out.
	void collectGarbage() {
		for (int i = 0; i < NUM_LANES; i++)
			delete garbage[i].exchange(nullptr);
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		for (int i = 0; i < NUM_LANES; i++)
			loadLane(i, "");
		tr.seekTo(0.0);
		tr.playing = false;
		loop = false;
		bpm = 120.0;
		ppqn = 1;
	}

	void process(const ProcessArgs& args) override {
		const double sr = args.sampleRate;

		// Take newly loaded stems (only when the previous one has been collected).
		const Stem* stems[NUM_LANES];
		double maxDur = 0.0;
		for (int i = 0; i < NUM_LANES; i++) {
			if (!garbage[i].load(std::memory_order_acquire)) {
				Stem* p = pending[i].exchange(nullptr, std::memory_order_acq_rel);
				if (p) {
					garbage[i].store(current[i].load(std::memory_order_relaxed), std::memory_order_release);
					current[i].store(p, std::memory_order_release);
				}
			}
			stems[i] = current[i].load(std::memory_order_relaxed);
			if (stems[i])
				maxDur = std::max(maxDur, stems[i]->duration());
		}

		// Chain: a Vol touching our left side leads us, unless it is already the last unit a chain allows.
		// Same messages and timing as Tracker (tracker/Chain.hpp); only Vols chain with Vols.
		Module* leftM = leftExpander.module;
		Module* rightM = rightExpander.module;
		const bool leftIsVol = leftM && leftM->model == modelVol;
		const bool rightIsVol = rightM && rightM->model == modelVol;
		const ChainDown* in = nullptr;
		if (leftIsVol) {
			const ChainDown* m = (const ChainDown*) leftExpander.consumerMessage;
			if (m->frame == args.frame - 1 && m->unit + 1 < MAX_UNITS)
				in = m;
		}
		const ChainUp* fromRight = nullptr;
		if (rightIsVol) {
			const ChainUp* m = (const ChainUp*) rightExpander.consumerMessage;
			if (m->frame == args.frame - 1 && m->following)
				fromRight = m;
		}
		const int unit = in ? in->unit + 1 : 0;
		// Longest stem here and in every unit to our right.
		const double tailMax = std::max(maxDur, fromRight ? fromRight->chainMax : 0.0);

		// Tempo: the menu BPM, or the clock when one is patched and running. It sets the effect grid only.
		// A follower takes its leader's grid, position and play state; its CLOCK, PLAY and RESET are ignored.
		double tempo, chainMax;
		bool clockOk, loopShown;
		if (in) {
			tr.follow(*in);
			if (clock.seenEdge)
				clock.reset();
			grid.beatLen = in->beatLen;
			grid.offset = in->offset;
			chainMax = in->chainMax;
			tempo = in->bpm;
			clockOk = in->clock;
			loopShown = in->loop;
		}
		else {
			if (tr.following)
				params[PLAY_BUTTON_PARAM].setValue(0.f); // detached: stop rather than drift out of time
			tr.unfollow();
			if (inputs[CLOCK_IN_INPUT].isConnected())
				clock.process(inputs[CLOCK_IN_INPUT].getVoltage(), sr, ppqn);
			else if (clock.seenEdge)
				clock.reset();
			clockOk = inputs[CLOCK_IN_INPUT].isConnected() && clock.valid;
			tempo = clockOk ? clock.bpm : bpm;
			grid.beatLen = 60.0 / tempo;
			grid.offset = 0.0;
			chainMax = tailMax;
			loopShown = loop;
		}

		// One effect per lane: a newly lit button switches the others in its lane off.
		int selFx[NUM_LANES];
		for (int i = 0; i < NUM_LANES; i++) {
			const int base = LANE1_REV_PARAM + i * NUM_COLS;
			bool on[NUM_COLS];
			for (int c = 0; c < NUM_COLS; c++)
				on[c] = params[base + c].getValue() > 0.5f;
			const int clear = radioSelect(on, wasOn[i], selCol[i]);
			for (int c = 0; clear && c < NUM_COLS; c++)
				if (clear & (1 << c))
					params[base + c].setValue(0.f);
			selFx[i] = selCol[i] >= 0 ? COL_FX[selCol[i]] : FX_NONE;
		}

		double lenBeats[NUM_FX];
		auto lenAt = [&](int p) { return LENGTH_BEATS[clamp((int) std::round(params[p].getValue()), 0, NUM_LENGTHS - 1)]; };
		lenBeats[FX_ROLL] = lenAt(ROLL_LEN_KNOB_PARAM);
		lenBeats[FX_REVERSE] = 1.0; // reverse runs for as long as the gate is held
		lenBeats[FX_STOP] = lenAt(TIME_KNOB_PARAM);
		lenBeats[FX_STUTTER] = lenAt(STUT_LEN_KNOB_PARAM);

		// Transport. PLAY is a latching button; a trigger at PLAY toggles it. Read now, applied after rendering
		// (as on Tracker) so the unit to our right, a frame behind, starts and resets on the same sample.
		// The triggers run on a follower too, so a gate held while linked doesn't fire on unlinking.
		bool playOn = params[PLAY_BUTTON_PARAM].getValue() > 0.5f;
		const bool playTrig = playIn.process(inputs[PLAY_IN_INPUT].getVoltage(), 0.1f, 1.f);
		bool rst = resetBtn.process(params[RESET_BUTTON_PARAM].getValue() > 0.f);
		if (resetIn.process(inputs[RESET_IN_INPUT].getVoltage(), 0.1f, 1.f))
			rst = true;
		if (in)
			rst = false;
		else if (playTrig) {
			playOn = !playOn;
			params[PLAY_BUTTON_PARAM].setValue(playOn ? 1.f : 0.f);
		}
		const bool wasPlaying = tr.playing;

		const double t = tr.t;

		// CV IN gate -> one audible lane.
		cvTrig.process(inputs[CV_IN_INPUT].getVoltage(), 0.1f, 1.f);
		const bool high = cvTrig.isHigh();
		if (high && !gateHigh)
			router.gateOn(lanes, stems, selFx, t, grid, lenBeats, dbToLin(params[THRESHOLD_KNOB_PARAM].getValue()), random::uniform());
		else if (!high && gateHigh)
			router.gateOff(lanes, t, grid);
		gateHigh = high;

		const float dxf = 1.f / (0.008f * sr);
		tr.rampGain(1.f / (0.005f * sr));
		const float g = tr.runGain * 5.f;
		for (int i = 0; i < NUM_LANES; i++) {
			float l, r;
			lanes[i].render(stems[i], t, grid, dxf, l, r);
			l *= g;
			r *= g;
			const int lo = LANE1_LEFT_OUT_OUTPUT + 2 * i, ro = lo + 1;
			if (outputs[lo].isConnected() && !outputs[ro].isConnected())
				outputs[lo].setVoltage(0.5f * (l + r));
			else
				outputs[lo].setVoltage(l);
			outputs[ro].setVoltage(r);
		}

		tr.advance(sr, chainMax, loop);
		if (in) {
			// Show the leader's play state (the button is shaded and ignored here).
			if ((params[PLAY_BUTTON_PARAM].getValue() > 0.5f) != tr.playing)
				params[PLAY_BUTTON_PARAM].setValue(tr.playing ? 1.f : 0.f);
		}
		else {
			if (wasPlaying && !tr.playing) {
				playOn = false; // reached the end without Loop
				params[PLAY_BUTTON_PARAM].setValue(0.f);
			}
			// Starting at the end rewinds first (Transport::control).
			tr.control(playOn != tr.playing, rst, false, 0.f, chainMax);
		}

		// Next frame's clock to the unit on the right, chain info to the unit on the left.
		if (rightIsVol) {
			ChainDown* m = (ChainDown*) rightM->leftExpander.producerMessage;
			m->frame = args.frame;
			m->unit = unit;
			m->t = tr.t;
			m->seekSeq = tr.seekSeq;
			m->playing = tr.playing;
			m->speed = tr.speed;
			m->beatLen = grid.beatLen;
			m->offset = grid.offset;
			m->chainMax = chainMax;
			m->loop = loopShown;
			m->clock = clockOk;
			m->sync = false;
			m->bpm = tempo;
			rightM->leftExpander.requestMessageFlip();
		}
		if (leftIsVol) {
			ChainUp* m = (ChainUp*) leftM->rightExpander.producerMessage;
			m->frame = args.frame;
			m->following = in != nullptr;
			m->chainMax = tailMax;
			m->play = m->reset = m->seek = false; // Vol followers don't drive the leader
			m->seekFrac = 0.f;
			leftM->rightExpander.requestMessageFlip();
		}
		dispUnit = unit;
		dispLoop = loopShown;

		if (uiDivider.process()) {
			const float thr = dbToLin(params[THRESHOLD_KNOB_PARAM].getValue());
			int cand[NUM_LANES];
			const int n = Router::eligible(stems, selFx, tr.t, grid, lenBeats, thr, cand);
			for (int i = 0; i < NUM_LANES; i++) {
				dispEligible[i] = false;
				dispFx[i] = lanes[i].activeFx();
				dispSel[i] = selFx[i];
				dispLevel[i] = stems[i] ? stems[i]->rmsAt(lanes[i].lastReadPos) : 0.f;
				dispRead[i] = lanes[i].lastReadPos;
			}
			for (int k = 0; k < n; k++)
				dispEligible[cand[k]] = true;
			dispThreshold = thr;
			dispT = tr.t;
			dispBpm = tempo;
			dispClock = clockOk;
		}
	}

	json_t* dataToJson() override {
		json_t* root = json_object();
		json_t* arr = json_array();
		for (int i = 0; i < NUM_LANES; i++)
			json_array_append_new(arr, json_string(paths[i].c_str()));
		json_object_set_new(root, "lanes", arr);
		json_object_set_new(root, "loop", json_boolean(loop));
		json_object_set_new(root, "bpm", json_real(bpm));
		json_object_set_new(root, "ppqn", json_integer(ppqn));
		return root;
	}

	void dataFromJson(json_t* root) override {
		if (json_t* j = json_object_get(root, "loop"))
			loop = json_boolean_value(j);
		if (json_t* j = json_object_get(root, "bpm"))
			bpm = clamp((float) json_number_value(j), 20.f, 400.f);
		if (json_t* j = json_object_get(root, "ppqn"))
			ppqn = std::max(1, (int) json_integer_value(j));
		if (json_t* arr = json_object_get(root, "lanes")) {
			for (int i = 0; i < NUM_LANES && i < (int) json_array_size(arr); i++) {
				const char* s = json_string_value(json_array_get(arr, i));
				if (s && *s)
					loadLane(i, s);
			}
		}
	}
};

// ---------------------------------------------------------------- UI

static std::string lastDir;

static void openLoadDialog(Vol* m, int lane) {
	osdialog_filters* filters = osdialog_filters_parse("WAV:wav,WAV");
	char* p = osdialog_file(OSDIALOG_OPEN, lastDir.empty() ? NULL : lastDir.c_str(), NULL, filters);
	osdialog_filters_free(filters);
	if (!p)
		return;
	std::string path = p;
	std::free(p);
	lastDir = system::getDirectory(path);
	m->loadLane(lane, path);
}

static void openFolderDialog(Vol* m) {
	char* p = osdialog_file(OSDIALOG_OPEN_DIR, lastDir.empty() ? NULL : lastDir.c_str(), NULL, NULL);
	if (!p)
		return;
	std::string dir = p;
	std::free(p);
	lastDir = dir;
	std::vector<std::string> wavs;
	for (const std::string& e : system::getEntries(dir)) {
		std::string ext = string::lowercase(system::getExtension(e));
		if (ext == ".wav" || ext == "wav")
			wavs.push_back(e);
	}
	std::sort(wavs.begin(), wavs.end());
	for (int i = 0; i < NUM_LANES && i < (int) wavs.size(); i++)
		m->loadLane(i, wavs[i]);
}

// Level meter scale: -60 dB at the left edge, 0 dB at the right (same range as THRSH).
static float meterX(float lin) {
	float db = lin > 1e-6f ? 20.f * std::log10(lin) : -120.f;
	return clamp((db + 60.f) / 60.f, 0.f, 1.f);
}

namespace { // UI types local to this file (Tracker.cpp has its own LaneDisplay)

// One lane's screen: name, selected effect, level meter with the threshold mark, position, and a flash in the
// effect's colour when a gate lands here. Click to load a WAV.
struct VolLaneDisplay : Widget {
	Vol* module = nullptr;
	int lane = 0;
	uint32_t seenHits = 0;
	double flashStart = -10.0;
	std::string scrollName;
	double scrollStart = 0.0;

	float marqueeOffset(const std::string& name, float over) {
		const double hold = 1.5, pxPerSec = 15.0;
		double now = system::getTime();
		if (name != scrollName) {
			scrollName = name;
			scrollStart = now;
		}
		double travel = over / pxPerSec;
		double ph = std::fmod(now - scrollStart, hold + travel + hold);
		return (float) (dclamp(ph - hold, 0.0, travel) * pxPerSec);
	}

	void draw(const DrawArgs& args) override {
		brand::screen(args.vg, box.size);
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return Widget::drawLayer(args, layer);
		NVGcontext* vg = args.vg;
		auto font = VolTheme::textFont();
		if (!font)
			return;
		const float pad = 4.f, W = box.size.x, H = box.size.y;

		std::string name = string::f("LANE %d", (module ? module->dispUnit : 0) * NUM_LANES + lane + 1);
		NVGcolor nameCol = nvgRGB(0x64, 0x8d, 0xa6);
		const Stem* s = nullptr;
		int sel = FX_NONE, fx = FX_NONE;
		if (module) {
			s = module->current[lane].load();
			int st = module->loadState[lane].load();
			sel = module->dispSel[lane];
			fx = module->dispFx[lane];
			if (st == Vol::LOAD_BUSY)
				name = "loading...";
			else if (st == Vol::LOAD_ERROR) {
				name = "load failed";
				nameCol = nvgRGB(0xff, 0x55, 0x55);
			}
			else if (s && s->frames > 0) {
				name = s->name;
				nameCol = nvgRGB(0xdc, 0xeb, 0xf2);
			}
			else
				name = "click to load";

			uint32_t h = module->router.hits[lane];
			if (h != seenHits) {
				seenHits = h;
				flashStart = system::getTime();
			}
		}

		// Flash when a gate lands here.
		float flash = 1.f - (float) ((system::getTime() - flashStart) / 0.3);
		if (flash > 0.f) {
			NVGcolor c = fxColor(fx != FX_NONE ? fx : sel);
			c.a = 0.35f * flash;
			nvgBeginPath(vg);
			nvgRoundedRect(vg, 0, 0, W, H, 2.f);
			nvgFillColor(vg, c);
			nvgFill(vg);
		}

		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, 10.5f);
		// Selected effect on the right, bright while it plays.
		float tagW = 0.f;
		if (sel != FX_NONE) {
			const char* tag = FX_SHORT[sel];
			tagW = brand::textWidth(vg, tag) + 4.f;
			NVGcolor c = fxColor(sel);
			if (fx == FX_NONE)
				c.a = 0.55f;
			nvgFillColor(vg, c);
			nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP);
			nvgText(vg, W - pad, 3.f, tag, NULL);
		}
		const float avail = W - 2 * pad - tagW;
		const float over = brand::textWidth(vg, name) - avail;
		nvgFillColor(vg, nameCol);
		nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
		nvgSave(vg);
		nvgIntersectScissor(vg, pad, 0.f, avail, H);
		nvgText(vg, pad - (over > 0.f ? marqueeOffset(name, over) : 0.f), 3.f, name.c_str(), NULL);
		nvgRestore(vg);

		// Level meter: lit in the effect colour when a gate now would land here.
		const float barY = H - 11.f, barH = 4.f, barW = W - 2 * pad;
		nvgBeginPath(vg);
		nvgRect(vg, pad, barY, barW, barH);
		nvgFillColor(vg, nvgRGB(0x14, 0x23, 0x3a));
		nvgFill(vg);
		if (module && s && s->frames > 0) {
			const bool ok = module->dispEligible[lane];
			nvgBeginPath(vg);
			nvgRect(vg, pad, barY, barW * meterX(module->dispLevel[lane]), barH);
			nvgFillColor(vg, ok ? fxColor(sel) : nvgRGB(0x3a, 0x55, 0x6a));
			nvgFill(vg);
		}
		const float tx = pad + barW * meterX(module ? module->dispThreshold : 0.0316f);
		nvgBeginPath(vg);
		nvgRect(vg, tx - 0.5f, barY - 1.5f, 1.f, barH + 3.f);
		nvgFillColor(vg, nvgRGB(0xff, 0xff, 0xff));
		nvgFill(vg);

		// Timeline, as on Tracker: progress and playhead; while an effect plays, a white tick where the lane
		// returns on release (Flux position) and one in the effect colour where it is reading.
		const float tlY = H - 4.f, tlH = 2.f;
		nvgBeginPath(vg);
		nvgRect(vg, pad, tlY, barW, tlH);
		nvgFillColor(vg, nvgRGB(0x14, 0x23, 0x3a));
		nvgFill(vg);
		if (module && s && s->frames > 0) {
			const double dur = s->duration();
			const float mx = pad + barW * (float) dclamp(module->dispT / dur, 0.0, 1.0);
			nvgBeginPath(vg);
			nvgRect(vg, pad, tlY, mx - pad, tlH);
			nvgFillColor(vg, nvgRGB(0x2a, 0x6e, 0x82));
			nvgFill(vg);
			if (fx != FX_NONE) {
				const float rx = pad + barW * (float) dclamp(module->dispRead[lane] / dur, 0.0, 1.0);
				nvgBeginPath(vg);
				nvgRect(vg, mx - 0.5f, tlY - 1.f, 1.f, tlH + 2.f);
				nvgFillColor(vg, nvgRGB(0xff, 0xff, 0xff));
				nvgFill(vg);
				nvgBeginPath(vg);
				nvgRect(vg, rx - 1.f, tlY - 1.f, 2.f, tlH + 2.f);
				nvgFillColor(vg, fxColor(fx));
				nvgFill(vg);
			}
			else {
				nvgBeginPath(vg);
				nvgRect(vg, mx - 0.75f, tlY - 1.f, 1.5f, tlH + 2.f);
				nvgFillColor(vg, nvgRGB(0x9e, 0xe4, 0xaa));
				nvgFill(vg);
			}
		}
		Widget::drawLayer(args, layer);
	}

	void onButton(const ButtonEvent& e) override {
		if (module && e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
			openLoadDialog(module, lane);
			e.consume(this);
			return;
		}
		Widget::onButton(e);
	}
};

// Context-menu tempo: type a BPM and press Enter.
struct BpmField : ui::TextField {
	Vol* module;
	BpmField(Vol* m) : module(m) {
		box.size.x = 100.f;
		text = string::f("%g", m->bpm);
		selectAll();
	}
	void onSelectKey(const SelectKeyEvent& e) override {
		if (e.action == GLFW_PRESS && (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER)) {
			float v = 0.f;
			if (std::sscanf(text.c_str(), "%f", &v) == 1 && v >= 20.f && v <= 400.f)
				module->bpm = v;
			if (ui::MenuOverlay* o = getAncestorOfType<ui::MenuOverlay>())
				o->requestDelete();
			e.consume(this);
		}
		if (!e.getTarget())
			ui::TextField::onSelectKey(e);
	}
};

// The skin's panel text; a linked unit's title reads "V O L +" (as Tracker's does).
struct VolLabels : VolSkinLabels {
	Vol* module = nullptr;

	void draw(const DrawArgs& args) override {
		if (!module || module->dispUnit == 0)
			return VolSkinLabels::draw(args);
		// Everything below the title bar from the skin, then the title redrawn with the "+" and centred.
		// Title position, size and colour as in design/vol/Vol.skin.json.
		nvgSave(args.vg);
		nvgIntersectScissor(args.vg, 0.f, mm2px(16.f), box.size.x, box.size.y);
		VolSkinLabels::draw(args);
		nvgRestore(args.vg);
		std::shared_ptr<window::Font> font = VolTheme::displayFont();
		if (font)
			drawText(args.vg, font, 63.5f, 10.0f, "V O L +", 6.003f, VolTheme::title(), NVG_ALIGN_CENTER, 0.0f);
	}
};

// Over CLOCK, PLAY and RESET while chained: the first Vol's transport and tempo rule, these are ignored.
struct LinkedShade : Widget {
	Vol* module = nullptr;

	void draw(const DrawArgs& args) override {
		if (!module || module->dispUnit == 0)
			return;
		nvgBeginPath(args.vg);
		nvgRoundedRect(args.vg, 0, 0, box.size.x, box.size.y, 2.f);
		nvgFillColor(args.vg, nvgRGBA(0xdd, 0xdd, 0xdd, 0xc8)); // greyed out, like a disabled Mac control
		nvgFill(args.vg);
	}
};

} // namespace

struct VolWidget : ModuleWidget {
	Vol* vmodule;

	VolWidget(Vol* module) : vmodule(module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Vol.svg")));
		brand::addScrews(this);

		// Panel text from the skin (Rack's SVG renderer ignores <text>).
		VolLabels* labels = new VolLabels;
		labels->module = module;
		labels->box.size = box.size;
		addChild(labels);

		VolSkin::addWidgets(this, module);

		// CLOCK + PLAY (x 27-53 mm) and RESET (100.5-117 mm), labels included; positions from the skin.
		for (math::Vec span : {math::Vec(27.f, 53.f), math::Vec(100.5f, 117.f)}) {
			LinkedShade* shade = new LinkedShade;
			shade->module = module;
			shade->box.pos = mm2px(Vec(span.x, 98.5f));
			shade->box.size = mm2px(Vec(span.y - span.x, 13.f));
			addChild(shade);
		}
	}

	int namedUnit = 0;

	// Called by VolSkin::addWidgets for each lane screen.
	void addDisplay1Widget(int index, math::Rect box) {
		VolLaneDisplay* d = new VolLaneDisplay;
		d->module = vmodule;
		d->lane = index;
		d->box = box;
		addChild(d);
	}

	void step() override {
		if (Vol* m = getModule<Vol>()) {
			m->collectGarbage();
			if (m->dispUnit != namedUnit) {
				namedUnit = m->dispUnit;
				m->nameControls(namedUnit);
			}
		}
		ModuleWidget::step();
	}

	// Loop, tempo and clock settings: the first Vol in a chain only.
	static void appendTransportMenu(Menu* menu, Vol* m) {
		menu->addChild(createBoolPtrMenuItem("Loop (wrap to start at the end of the longest stem)", "", &m->loop));
		menu->addChild(createSubmenuItem("Tempo (stems' BPM)", m->dispClock ? string::f("clock %.1f", m->dispBpm) : string::f("%g", m->bpm), [=](Menu* sub) {
			if (m->dispClock)
				sub->addChild(createMenuLabel("A running clock overrides this"));
			sub->addChild(createMenuLabel("Type a BPM, then Enter:"));
			sub->addChild(new BpmField(m));
			for (double v : {90.0, 100.0, 110.0, 120.0, 125.0, 128.0, 140.0, 174.0})
				sub->addChild(createCheckMenuItem(string::f("%g", v), "", [=]() { return m->bpm == v; }, [=]() { m->bpm = v; }));
		}));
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
	}

	void appendContextMenu(Menu* menu) override {
		Vol* m = getModule<Vol>();
		menu->addChild(new MenuSeparator);
		const int unit = m->dispUnit;
		if (unit > 0)
			menu->addChild(createMenuLabel(string::f("Linked as lanes %d-%d: play, reset, tempo and loop follow the first Vol", unit * NUM_LANES + 1, unit * NUM_LANES + NUM_LANES)));
		else
			appendTransportMenu(menu, m);
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("Load folder of stems (first 6 WAVs)...", "", [=]() { openFolderDialog(m); }));
		menu->addChild(createMenuItem("Clear all stems", "", [=]() {
			for (int i = 0; i < NUM_LANES; i++)
				m->loadLane(i, "");
		}));
		for (int i = 0; i < NUM_LANES; i++) {
			const Stem* s = m->current[i].load();
			std::string name = (s && s->frames > 0) ? s->name : "empty";
			menu->addChild(createSubmenuItem(string::f("Lane %d", unit * NUM_LANES + i + 1), name, [=](Menu* sub) {
				sub->addChild(createMenuItem("Load WAV...", "", [=]() { openLoadDialog(m, i); }));
				sub->addChild(createMenuItem("Clear", "", [=]() { m->loadLane(i, ""); }));
			}));
		}
	}
};

Model* modelVol = createModel<Vol, VolWidget>("Vol");
