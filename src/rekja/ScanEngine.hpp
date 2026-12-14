// Rekja scan engine (no Rack dependency): image -> edge polylines -> crossings of a moving scan line -> CV voices.
// Ported from the Scanline project's scanning (d:/dev_projects_git/scanline), first prototyped on branch scanline-spike.
//
// Pipeline (built once per image and per SENS setting, on a worker thread):
//   toGray     8-bit pixels -> luminance 0..1, box-downscaled so the longer side <= maxDim
//   canny      Gaussian blur, Sobel, non-maximum suppression, hysteresis (thresholds as in Scanline's Canny)
//   linkEdges  1-px edge pixels -> open chains (Scanline used cv2.findContours, which traces each thin edge
//              as a closed loop and so reports every line twice; open chains give one crossing per line)
//   simplify   Douglas-Peucker
//   Scene      polylines in normalised coords + segments bucketed by column for the audio thread
// Vertical scans use a second Scene built from the image turned a quarter (transpose()).
// Audio thread: Scanner::process -> Scene::crossings(x) (exact, no allocation) -> Voices (stable channel per contour).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace scan {

struct Gray {
	int w = 0, h = 0;
	std::vector<float> v;
	float at(int x, int y) const { return v[(size_t) y * w + x]; }
};

// 8-bit pixels with ch channels (1 gray, 2 gray+alpha, 3 RGB, 4 RGBA; alpha composites onto black)
// -> luminance, box-averaged by an integer factor so that max(w, h) <= maxDim.
inline Gray toGray(const uint8_t* px, int w, int h, int ch, int maxDim) {
	int s = 1;
	while (std::max(w, h) / s > maxDim)
		s++;
	Gray g;
	g.w = w / s;
	g.h = h / s;
	g.v.assign((size_t) g.w * g.h, 0.f);
	float norm = 1.f / (255.f * s * s);
	for (int y = 0; y < g.h; y++)
		for (int x = 0; x < g.w; x++) {
			float sum = 0.f;
			for (int j = 0; j < s; j++)
				for (int i = 0; i < s; i++) {
					const uint8_t* p = px + ((size_t) (y * s + j) * w + (x * s + i)) * ch;
					float l = ch >= 3 ? 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2] : p[0];
					if (ch == 2) l *= p[1] / 255.f;
					if (ch == 4) l *= p[3] / 255.f;
					sum += l;
				}
			g.v[(size_t) y * g.w + x] = sum * norm;
		}
	return g;
}

struct EdgeParams {
	float sigma = 1.1f; // Gaussian blur (OpenCV's sigma for a 5x5 kernel, as Scanline's BLUR_KERNEL = 5)
	float low = 0.2f;   // hysteresis thresholds on the Sobel magnitude of a 0..1 image
	float high = 0.6f;  // (= Scanline's CANNY_LOW/HIGH 50/150 on 0..255)
};

// Returns w*h bytes, 255 on edge pixels.
inline std::vector<uint8_t> canny(const Gray& g, const EdgeParams& p) {
	const int w = g.w, h = g.h;
	const size_t n = (size_t) w * h;
	std::vector<uint8_t> out(n, 0);
	if (w < 5 || h < 5) return out;

	// Separable Gaussian blur, edges clamped.
	int r = std::max(1, (int) std::ceil(3.f * p.sigma));
	std::vector<float> k(2 * r + 1);
	float ks = 0.f;
	for (int i = -r; i <= r; i++)
		ks += k[i + r] = std::exp(-0.5f * i * i / (p.sigma * p.sigma));
	for (float& v : k)
		v /= ks;
	std::vector<float> tmp(n), b(n);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			float s = 0.f;
			for (int i = -r; i <= r; i++)
				s += k[i + r] * g.at(std::min(w - 1, std::max(0, x + i)), y);
			tmp[(size_t) y * w + x] = s;
		}
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			float s = 0.f;
			for (int i = -r; i <= r; i++)
				s += k[i + r] * tmp[(size_t) std::min(h - 1, std::max(0, y + i)) * w + x];
			b[(size_t) y * w + x] = s;
		}

	// Sobel.
	std::vector<float> gx(n, 0.f), gy(n, 0.f), mag(n, 0.f);
	auto B = [&](int x, int y) { return b[(size_t) y * w + x]; };
	for (int y = 1; y < h - 1; y++)
		for (int x = 1; x < w - 1; x++) {
			float sx = (B(x + 1, y - 1) + 2 * B(x + 1, y) + B(x + 1, y + 1)) - (B(x - 1, y - 1) + 2 * B(x - 1, y) + B(x - 1, y + 1));
			float sy = (B(x - 1, y + 1) + 2 * B(x, y + 1) + B(x + 1, y + 1)) - (B(x - 1, y - 1) + 2 * B(x, y - 1) + B(x + 1, y - 1));
			size_t i = (size_t) y * w + x;
			gx[i] = sx;
			gy[i] = sy;
			mag[i] = std::sqrt(sx * sx + sy * sy);
		}

	// Non-maximum suppression along the gradient (4 directions) + double threshold.
	std::vector<uint8_t> state(n, 0); // 1 weak, 2 strong
	std::vector<int> stack;
	for (int y = 2; y < h - 2; y++)
		for (int x = 2; x < w - 2; x++) {
			size_t i = (size_t) y * w + x;
			float m = mag[i];
			if (m < p.low) continue;
			float ax = std::fabs(gx[i]), ay = std::fabs(gy[i]);
			float n1, n2;
			if (ay <= ax * 0.41421356f) { n1 = mag[i - 1]; n2 = mag[i + 1]; }
			else if (ay >= ax * 2.41421356f) { n1 = mag[i - w]; n2 = mag[i + w]; }
			else if (gx[i] * gy[i] > 0) { n1 = mag[i - w - 1]; n2 = mag[i + w + 1]; }
			else { n1 = mag[i - w + 1]; n2 = mag[i + w - 1]; }
			if (m < n1 || m <= n2) continue;
			if (m >= p.high) {
				state[i] = 2;
				stack.push_back((int) i);
			}
			else state[i] = 1;
		}
	// Hysteresis: weak pixels survive when connected to a strong one.
	while (!stack.empty()) {
		int i = stack.back();
		stack.pop_back();
		if (out[i]) continue;
		out[i] = 255;
		int x = i % w, y = i / w;
		for (int dy = -1; dy <= 1; dy++)
			for (int dx = -1; dx <= 1; dx++) {
				int j = (y + dy) * w + (x + dx);
				if (state[j] && !out[j]) stack.push_back(j);
			}
	}
	return out;
}

struct Pt {
	float x, y;
};

// Edge pixels -> chains of pixel centres. Chains start at end points (one neighbour) where there are any and are
// walked in both directions from the start pixel; a chain that ends next to where it began is closed.
inline std::vector<std::vector<Pt>> linkEdges(std::vector<uint8_t> e, int w, int h) {
	static const int DX[8] = {1, 0, -1, 0, 1, -1, -1, 1};
	static const int DY[8] = {0, 1, 0, -1, 1, 1, -1, -1}; // 4-neighbours first: fewer stray pixels
	auto neighbours = [&](int x, int y) {
		int c = 0;
		for (int k = 0; k < 8; k++) {
			int nx = x + DX[k], ny = y + DY[k];
			if (nx >= 0 && ny >= 0 && nx < w && ny < h && e[(size_t) ny * w + nx]) c++;
		}
		return c;
	};
	auto step = [&](int& x, int& y) {
		for (int k = 0; k < 8; k++) {
			int nx = x + DX[k], ny = y + DY[k];
			if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
			uint8_t& v = e[(size_t) ny * w + nx];
			if (v == 255) {
				v = 1; // visited
				x = nx;
				y = ny;
				return true;
			}
		}
		return false;
	};
	std::vector<std::vector<Pt>> chains;
	auto trace = [&](int sx, int sy) {
		e[(size_t) sy * w + sx] = 1;
		std::vector<Pt> a{{sx + 0.5f, sy + 0.5f}}, bk;
		int x = sx, y = sy;
		while (step(x, y))
			a.push_back({x + 0.5f, y + 0.5f});
		x = sx;
		y = sy;
		while (step(x, y))
			bk.push_back({x + 0.5f, y + 0.5f});
		std::reverse(bk.begin(), bk.end());
		bk.insert(bk.end(), a.begin(), a.end());
		if (bk.size() >= 8 && std::fabs(bk.front().x - bk.back().x) <= 1.f && std::fabs(bk.front().y - bk.back().y) <= 1.f)
			bk.push_back(bk.front());
		chains.push_back(std::move(bk));
	};
	std::vector<int> ends;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			if (e[(size_t) y * w + x] && neighbours(x, y) == 1) ends.push_back(y * w + x);
	for (int i : ends)
		if (e[i] == 255) trace(i % w, i / w);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			if (e[(size_t) y * w + x] == 255) trace(x, y);
	return chains;
}

// Douglas-Peucker, eps in the points' units.
inline std::vector<Pt> simplify(const std::vector<Pt>& p, float eps) {
	if (p.size() < 3) return p;
	std::vector<uint8_t> keep(p.size(), 0);
	keep.front() = keep.back() = 1;
	std::vector<std::pair<size_t, size_t>> st{{0, p.size() - 1}};
	while (!st.empty()) {
		const size_t i = st.back().first, j = st.back().second;
		st.pop_back();
		float dx = p[j].x - p[i].x, dy = p[j].y - p[i].y, len = std::sqrt(dx * dx + dy * dy);
		float best = -1.f;
		size_t bi = i;
		for (size_t k = i + 1; k < j; k++) {
			float ex = p[k].x - p[i].x, ey = p[k].y - p[i].y;
			float d = len > 1e-6f ? std::fabs(ex * dy - ey * dx) / len : std::sqrt(ex * ex + ey * ey);
			if (d > best) { best = d; bi = k; }
		}
		if (best > eps) {
			keep[bi] = 1;
			st.push_back({i, bi});
			st.push_back({bi, j});
		}
	}
	std::vector<Pt> out;
	for (size_t k = 0; k < p.size(); k++)
		if (keep[k]) out.push_back(p[k]);
	return out;
}

struct Polyline {
	std::vector<Pt> pts; // normalised: x, y in 0..1, y = 0 at the top
	float thickness;     // bounding-box height / image height (Scanline's "thickness")
	int id;              // the contour it came from (the radar scene splits contours; voices follow contours)
};

struct Segment {
	float x0, y0, x1, y1; // x0 < x1
	int line;
};

struct Crossing {
	float y; // 0 top .. 1 bottom
	float thickness;
	int line; // contour id (Polyline::id)
};

struct SceneParams {
	EdgeParams edge;
	float simplifyPx = 1.0f;   // Douglas-Peucker tolerance in pixels of the working image
	float minLength = 0.03f;   // drop chains shorter than this fraction of max(w, h)
	float verticalDeg = 15.f;  // segments within this angle of vertical never sound (Scanline's VERTICAL_THRESHOLD)
	int cols = 512;            // column buckets for crossing lookup
};

struct Scene {
	int w = 0, h = 0; // working image size (pixels)
	std::vector<Polyline> lines;
	std::vector<Segment> segs;
	int cols = 0;
	float mergeScale = 1.f; // merge arrives as a fraction of the image height; this turns it into scene y units
	std::vector<int> colStart, colSegs; // bucket c holds colSegs[colStart[c] .. colStart[c + 1])

	enum { MAX_RAW = 256 };

	// Crossings of the vertical line at x (0..1), sorted top to bottom. Crossings closer than merge (fraction of
	// height) to the previous one collapse into their mean (the two edges of a drawn stroke). Writes at most max.
	// No allocation.
	int crossings(float x, Crossing* out, int max, float merge = 0.015f) const {
		if (cols <= 0 || !(x >= 0.f && x < 1.f)) return 0;
		merge *= mergeScale;
		int c = std::min(cols - 1, (int) (x * cols));
		Crossing raw[MAX_RAW];
		int n = 0;
		for (int k = colStart[c]; k < colStart[c + 1] && n < MAX_RAW; k++) {
			const Segment& s = segs[colSegs[k]];
			if (x < s.x0 || x >= s.x1) continue;
			float y = s.y0 + (x - s.x0) / (s.x1 - s.x0) * (s.y1 - s.y0);
			// insertion sort by y
			int i = n++;
			while (i > 0 && raw[i - 1].y > y) {
				raw[i] = raw[i - 1];
				i--;
			}
			raw[i] = {y, lines[s.line].thickness, lines[s.line].id};
		}
		// Merge runs of close crossings into their mean (the middle of a drawn stroke).
		int m = 0, run = 0;
		float sum = 0.f;
		for (int i = 0; i < n; i++) {
			if (m > 0 && raw[i].y - raw[i - 1].y < merge) {
				sum += raw[i].y;
				run++;
				out[m - 1].y = sum / run;
				out[m - 1].thickness = std::max(out[m - 1].thickness, raw[i].thickness);
				continue;
			}
			if (m == max) break;
			out[m++] = raw[i];
			sum = raw[i].y;
			run = 1;
		}
		return m;
	}
};

// Segments of sc.lines (normalised; sc.w x sc.h pixel aspect for the angle test) -> column buckets for crossings().
// Segments within verticalDeg of vertical are left out (0: only exactly vertical ones).
inline void indexScene(Scene& sc, float verticalDeg) {
	sc.segs.clear();
	float tanV = std::tan(verticalDeg * 3.14159265f / 180.f);
	for (int li = 0; li < (int) sc.lines.size(); li++) {
		const auto& pts = sc.lines[li].pts;
		for (size_t i = 1; i < pts.size(); i++) {
			Pt a = pts[i - 1], b = pts[i];
			float dxp = (b.x - a.x) * sc.w, dyp = (b.y - a.y) * sc.h;
			if (std::fabs(dxp) < 1e-4f || std::fabs(dxp) < std::fabs(dyp) * tanV) continue; // near vertical
			if (a.x > b.x) std::swap(a, b);
			sc.segs.push_back({a.x, a.y, b.x, b.y, li});
		}
	}
	// Column buckets.
	std::vector<int> count(sc.cols + 1, 0);
	auto colRange = [&](const Segment& s, int& c0, int& c1) {
		c0 = std::max(0, std::min(sc.cols - 1, (int) (s.x0 * sc.cols)));
		c1 = std::max(0, std::min(sc.cols - 1, (int) (s.x1 * sc.cols)));
	};
	for (const Segment& s : sc.segs) {
		int c0, c1;
		colRange(s, c0, c1);
		for (int c = c0; c <= c1; c++)
			count[c + 1]++;
	}
	sc.colStart.assign(sc.cols + 1, 0);
	for (int c = 0; c < sc.cols; c++)
		sc.colStart[c + 1] = sc.colStart[c] + count[c + 1];
	sc.colSegs.assign(sc.colStart[sc.cols], 0);
	std::vector<int> fill(sc.colStart.begin(), sc.colStart.end() - 1);
	for (int k = 0; k < (int) sc.segs.size(); k++) {
		int c0, c1;
		colRange(sc.segs[k], c0, c1);
		for (int c = c0; c <= c1; c++)
			sc.colSegs[fill[c]++] = k;
	}
}

inline Scene buildScene(const Gray& g, const SceneParams& p) {
	Scene sc;
	sc.w = g.w;
	sc.h = g.h;
	sc.cols = p.cols;
	std::vector<uint8_t> edges = canny(g, p.edge);
	float minLen = p.minLength * std::max(g.w, g.h);
	for (auto& chain : linkEdges(std::move(edges), g.w, g.h)) {
		float len = 0.f;
		for (size_t i = 1; i < chain.size(); i++)
			len += std::hypot(chain[i].x - chain[i - 1].x, chain[i].y - chain[i - 1].y);
		if (len < minLen) continue;
		std::vector<Pt> s = simplify(chain, p.simplifyPx);
		if (s.size() < 2) continue;
		float y0 = 1e9f, y1 = -1e9f;
		for (Pt& q : s) {
			y0 = std::min(y0, q.y);
			y1 = std::max(y1, q.y);
			q.x /= g.w;
			q.y /= g.h;
		}
		sc.lines.push_back({std::move(s), std::min(1.f, (y1 - y0) / g.h), (int) sc.lines.size()});
	}
	indexScene(sc, p.verticalDeg);
	return sc;
}

// Polyphonic voice allocation: a crossing keeps its channel while its contour stays under the scan line.
// Key = contour id + its ordinal among that contour's crossings in this column (a closed shape crosses twice).
struct Voices {
	enum { MAX_CH = 16 };
	int channels = 8;
	int key[MAX_CH];
	float y[MAX_CH] = {};
	float thickness[MAX_CH] = {};
	bool gate[MAX_CH] = {};
	bool trig[MAX_CH] = {}; // true for one update when a channel takes a new contour
	int next = 0;           // round-robin start, so a freed channel is not reused at once

	Voices() { std::fill(key, key + MAX_CH, -1); }

	void update(const Crossing* c, int n) {
		int keys[Scene::MAX_RAW];
		bool used[Scene::MAX_RAW];
		for (int i = 0; i < n; i++) {
			int ord = 0;
			for (int j = 0; j < i; j++)
				ord += c[j].line == c[i].line;
			keys[i] = c[i].line * 8 + std::min(ord, 7);
			used[i] = false;
		}
		for (int ch = 0; ch < channels; ch++) {
			trig[ch] = false;
			if (key[ch] < 0) continue;
			int found = -1;
			for (int i = 0; i < n; i++)
				if (!used[i] && keys[i] == key[ch]) { found = i; break; }
			if (found < 0) {
				key[ch] = -1;
				gate[ch] = false;
				continue;
			}
			used[found] = true;
			y[ch] = c[found].y;
			thickness[ch] = c[found].thickness;
		}
		for (int i = 0; i < n; i++) { // new contours, top first
			if (used[i]) continue;
			for (int t = 0; t < channels; t++) {
				int ch = (next + t) % channels;
				if (key[ch] >= 0 || gate[ch]) continue;
				key[ch] = keys[i];
				y[ch] = c[i].y;
				thickness[ch] = c[i].thickness;
				gate[ch] = trig[ch] = true;
				next = (ch + 1) % channels;
				break;
			}
		}
	}
};

// y (0 top .. 1 bottom) -> V/oct: the top of the image is rangeOct octaves above baseV.
inline float pitchOf(float y, float rangeOct, float baseV = 0.f) {
	return baseV + (1.f - y) * rangeOct;
}

// Nearest note whose pitch class (relative to root, in semitones above C = 0 V) is set in the 12-bit mask.
inline float quantize(float v, uint16_t mask, int root = 0) {
	if (!(mask & 0xFFF)) return v;
	float semi = v * 12.f - root;
	int base = (int) std::floor(semi);
	float best = 0.f, bestD = 1e9f;
	for (int d = -12; d <= 12; d++) {
		int s = base + d;
		if (!(mask & (1 << (((s % 12) + 12) % 12)))) continue;
		float dist = std::fabs(s - semi);
		if (dist < bestD) { bestD = dist; best = (float) s; }
	}
	return (best + root) / 12.f;
}

struct ScaleDef {
	const char* name;
	uint16_t mask; // bit n = n semitones above the root
};

// From Scanline's midi_engine.py (a selection).
static const ScaleDef SCALES[] = {
	{"Chromatic", 0xFFF},
	{"Major", 0xAB5},
	{"Natural minor", 0x5AD},
	{"Harmonic minor", 0x9AD},
	{"Melodic minor", 0xAAD},
	{"Dorian", 0x6AD},
	{"Phrygian", 0x5AB},
	{"Lydian", 0xAD5},
	{"Mixolydian", 0x6B5},
	{"Locrian", 0x56B},
	{"Major pentatonic", 0x295},
	{"Minor pentatonic", 0x4A9},
	{"Blues", 0x4E9},
	{"Whole tone", 0x555},
	{"Hirajoshi", 0x18D},
	{"Japanese (in)", 0x1A3},
};
static const int NUM_SCALES = (int) (sizeof(SCALES) / sizeof(SCALES[0]));

// The image turned a quarter, so a horizontal scan of the result is a top-to-bottom scan of the original:
// out(x', y') = in(W - 1 - y', x'). Scan position x' = original y; crossing y' = 0 at the original's right edge,
// so pitch (high at y' = 0) rises from left to right.
inline Gray transpose(const Gray& g) {
	Gray t;
	t.w = g.h;
	t.h = g.w;
	t.v.resize(g.v.size());
	for (int y = 0; y < t.h; y++)
		for (int x = 0; x < t.w; x++)
			t.v[(size_t) y * t.w + x] = g.at(g.w - 1 - y, x);
	return t;
}

// ---- Radar (Scanline's radar scan): a ray from the image centre sweeps clockwise from 12 o'clock. Pitch rises with
// the distance from the centre (0 at the centre, 1 at the corners).

struct Polar {
	float a; // angle 0..1, 0 = 12 o'clock, clockwise
	float r; // distance from the centre / half the diagonal (in pixels, so the image's aspect is kept)
};

inline Polar toPolar(float x, float y, int w, int h) {
	const float px = (x - 0.5f) * w, py = (y - 0.5f) * h;
	float a = std::atan2(px, -py) / (2.f * 3.14159265f);
	if (a < 0.f) a += 1.f;
	if (a >= 1.f) a -= 1.f;
	return {a, std::min(1.f, std::hypot(px, py) / (0.5f * std::hypot((float) w, (float) h)))};
}

// The image's lines (from the left/right scene) in polar form: scene x = angle, scene y = 1 - r, so the far end of the
// ray is the "top" (highest pitch, first crossing). Each line is cut into ~1 px pieces (straight lines curve in polar
// form); pieces within verticalDeg of the ray direction never sound (the ray would cross their whole length at once)
// and split the line, as does 12 o'clock.
inline Scene buildRadarScene(const Scene& img, float verticalDeg, int cols) {
	Scene sc;
	const int W = 1440; // polar pixels: a quarter degree each
	const float R = 0.5f * std::hypot((float) img.w, (float) img.h);
	const int H = std::max(1, (int) std::lround(R));
	sc.w = W;
	sc.h = H;
	sc.cols = cols;
	if (img.w <= 0 || img.h <= 0) return sc;
	sc.mergeScale = img.h / R; // MERGE stays a fraction of the image height
	const float cosV = std::cos(verticalDeg * 3.14159265f / 180.f);
	for (const Polyline& l : img.lines) {
		std::vector<Pt> cur; // polar pixels
		auto flush = [&]() {
			if (cur.size() >= 2) {
				std::vector<Pt> s = simplify(cur, 0.5f);
				for (Pt& q : s) {
					q.x /= W;
					q.y /= H;
				}
				if (s.size() >= 2) sc.lines.push_back({std::move(s), l.thickness, l.id});
			}
			cur.clear();
		};
		auto add = [&](Pt p) { // image-normalised point
			const Polar q = toPolar(p.x, p.y, img.w, img.h);
			const Pt next = {q.a * W, (1.f - q.r) * H};
			if (!cur.empty()) {
				const float d = next.x - cur.back().x;
				if (std::fabs(d) > 0.5f * W) { // across 12 o'clock: end at the seam, carry on from the other side
					const bool fwd = d < 0.f;  // clockwise past 1 -> 0
					const float x1 = cur.back().x, x2 = next.x + (fwd ? W : -W), edge = fwd ? (float) W : 0.f;
					const float t = (edge - x1) / (x2 - x1);
					const float y = cur.back().y + t * (next.y - cur.back().y);
					cur.push_back({fwd ? W - 1e-3f : 0.f, y});
					flush();
					cur.push_back({fwd ? 0.f : W - 1e-3f, y});
				}
			}
			cur.push_back(next);
		};
		for (size_t i = 1; i < l.pts.size(); i++) {
			const Pt A = l.pts[i - 1], B = l.pts[i];
			const float len = std::hypot((B.x - A.x) * img.w, (B.y - A.y) * img.h);
			const int n = std::max(1, std::min(4096, (int) std::ceil(len)));
			for (int k = 0; k < n; k++) {
				const Pt p0 = {A.x + (B.x - A.x) * k / n, A.y + (B.y - A.y) * k / n};
				const Pt p1 = {A.x + (B.x - A.x) * (k + 1) / n, A.y + (B.y - A.y) * (k + 1) / n};
				// Angle between the piece and the ray through its middle, in pixels.
				const float rx = ((p0.x + p1.x) * 0.5f - 0.5f) * img.w, ry = ((p0.y + p1.y) * 0.5f - 0.5f) * img.h;
				const float sx = (p1.x - p0.x) * img.w, sy = (p1.y - p0.y) * img.h;
				const float rl = std::hypot(rx, ry), sl = std::hypot(sx, sy);
				if (sl < 1e-6f) continue;
				if (rl < 0.5f || std::fabs(rx * sx + ry * sy) > cosV * rl * sl) { // along the ray (or at the centre)
					flush();
					continue;
				}
				if (cur.empty()) add(p0);
				add(p1);
			}
		}
		flush();
	}
	indexScene(sc, 0.f);
	return sc;
}

enum Direction { DIR_LEFT_RIGHT, DIR_RIGHT_LEFT, DIR_TOP_BOTTOM, DIR_BOTTOM_TOP, DIR_RADAR, NUM_DIRS };

// Both scenes for one image and one set of edge parameters. Immutable once built.
struct ScanSet {
	Scene across; // left/right scans
	Scene down;   // top/bottom scans (built from transpose())
	Scene radar;  // radar (polar form of across's lines)
	static bool vertical(int dir) { return dir == DIR_TOP_BOTTOM || dir == DIR_BOTTOM_TOP; }
	const Scene& scene(int dir) const { return dir == DIR_RADAR ? radar : vertical(dir) ? down : across; }
	// Scan progress 0..1 -> x in the scene for this direction.
	static float sceneX(int dir, float progress) {
		const bool reverse = dir == DIR_RIGHT_LEFT || dir == DIR_BOTTOM_TOP;
		return reverse ? std::min(1.f - progress, 0.99999f) : progress;
	}
};

inline void buildScanSet(ScanSet& s, const Gray& g, const SceneParams& p) {
	s.across = buildScene(g, p);
	s.down = buildScene(transpose(g), p);
	s.radar = buildRadarScene(s.across, p.verticalDeg, 2 * p.cols);
}

// Edge thresholds for SENS (0..1): 0.5 = Scanline's Canny defaults, 1 = a quarter of them (more edges), 0 = 4x.
inline EdgeParams edgeForSens(float sens) {
	EdgeParams e;
	float k = std::pow(2.f, (0.5f - sens) * 4.f);
	e.low *= k;
	e.high *= k;
	return e;
}

// ---- Timing grid (Scanline's grid quantise) and retrigger

// GRID positions: steps per scan (0 = off). 3, 6, 12, 24, 48 give triplets against a power-of-two scan length.
static const int GRID_STEPS[] = {0, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};
static const int NUM_GRID = (int) (sizeof(GRID_STEPS) / sizeof(GRID_STEPS[0]));

// Step of progress (0..1) on a grid of steps per scan; -1 with the grid off. The epsilon keeps a clocked phase that
// lands exactly on a step boundary (k / steps in float) from rounding into the step before.
inline int gridStep(float progress, int steps) {
	if (steps <= 0) return -1;
	const int k = (int) std::floor(progress * steps + 1e-4f);
	return std::max(0, std::min(steps - 1, k));
}

// Where the scan reads the image: the start of the current step (voices hold within a step), or progress itself.
inline float gridProgress(float progress, int steps) {
	const int k = gridStep(progress, steps);
	return k < 0 ? progress : (float) k / steps;
}

enum RetrigMode { RETRIG_OFF, RETRIG_NOTE, RETRIG_STEP, NUM_RETRIG };

// Gate/trigger of one output (a poly channel or the top line), with re-strikes: the gate drops for gap samples, then
// rises again with a trigger, like a new note. NOTE re-strikes when the pitch moves to another semitone (with QUANT on,
// another scale note), with hysteresis so an edge's pixel staircase fluttering at a half-semitone boundary doesn't
// strike twice; STEP on every grid step. Plain state, no allocation.
struct Restrike {
	enum { HYST_CENTS = 15 }; // NOTE: strike once the pitch is 50 + this many cents from the last note
	int note = 0;     // NOTE mode: the semitone last struck; otherwise the nearest semitone of the pitch
	int gapLeft = 0;  // samples left with the gate held low
	bool gate = false, trig = false; // this sample's outputs

	// held: the voice's gate; fresh: it took a new line this sample; pitch: V/oct; stepEdge: the grid entered a new step.
	void process(bool held, bool fresh, float pitch, bool stepEdge, int mode, int gapSamples) {
		trig = false;
		const float semi = pitch * 12.f;
		const int n = (int) std::lround(semi);
		const bool moved = std::fabs(semi - note) >= 0.5f + HYST_CENTS * 0.01f;
		if (mode != RETRIG_NOTE || !held || fresh || gapLeft > 0 || moved)
			note = n;
		if (!held) {
			gapLeft = 0;
			gate = false;
			return;
		}
		if (fresh && !(gate && gapSamples > 0)) {
			gapLeft = 0;
			gate = trig = true;
			return;
		}
		if (fresh) { // a new line while the gate is still up: drop it first, or a gate-driven envelope hears no new note
			gapLeft = gapSamples;
			gate = false;
			return;
		}
		if (gapLeft > 0) { // mid re-strike: changes in this time don't strike again
			if (--gapLeft == 0)
				gate = trig = true;
			return;
		}
		gate = true;
		if ((mode == RETRIG_STEP && stepEdge) || (mode == RETRIG_NOTE && moved)) {
			if (gapSamples > 0) {
				gapLeft = gapSamples;
				gate = false;
			}
			else
				trig = true;
		}
	}
};

// ---- Chords on the top line (Scanline's chord mode)

// CHORD positions: tones per chord (0 = off). Every chord stacks thirds within the scale: degrees 0, 2, 4, ... of the
// scale from the root (triad, 7th, 9th, 11th, 13th).
static const int CHORD_TONES[] = {0, 3, 4, 5, 6, 7};
static const int NUM_CHORDS = (int) (sizeof(CHORD_TONES) / sizeof(CHORD_TONES[0]));

// The scale note steps scale tones above v (v itself snapped to the scale first). V/oct, C = 0 V.
inline float scaleStep(float v, int steps, uint16_t mask, int root) {
	mask &= 0xFFF;
	if (!mask) mask = 0xFFF;
	int s = (int) std::lround(quantize(v, mask, root) * 12.f) - root;
	for (int k = 0; k < steps; k++) {
		do s++;
		while (!(mask & (1 << (((s % 12) + 12) % 12))));
	}
	return (s + root) / 12.f;
}

// Chord of the given CHORD position on the scale note nearest rootV, lowest tone first. Returns the tone count.
inline int buildChord(float rootV, int type, uint16_t mask, int root, float* out) {
	const int n = CHORD_TONES[std::max(0, std::min(NUM_CHORDS - 1, type))];
	for (int k = 0; k < n; k++)
		out[k] = scaleStep(rootV, 2 * k, mask, root);
	return n;
}

// Strum: after a strike, chord tone k opens its gate (with a trigger) k * delay samples later, lowest tone first; a
// negative delay strums down from the highest tone. All gates follow held, so a re-strike's gap closes them together.
struct Strum {
	enum { MAX_TONES = 8 };
	int since = 1 << 30; // samples since the last strike
	bool gate[MAX_TONES] = {};
	bool trig[MAX_TONES] = {};

	void process(bool held, bool strike, int tones, int delay) {
		if (strike)
			since = 0;
		else if (since < (1 << 30))
			since++;
		const int d = std::abs(delay);
		for (int k = 0; k < MAX_TONES; k++) {
			const int order = delay >= 0 ? k : tones - 1 - k;
			const int at = order * d;
			gate[k] = held && k < tones && since >= at;
			trig[k] = gate[k] && since == at;
		}
	}
};

// One sample of the scanner: crossings at the scan position -> poly voices + the top line. Plain state, no
// allocation; the caller turns trig flags into pulses.
struct Scanner {
	Voices voices;
	float topY = 0.f; // last top line (held while the gate is low)
	int topLine = -1;
	bool topGate = false, topTrig = false;
	int numCrossings = 0;
	Crossing cr[Voices::MAX_CH];

	void setChannels(int n) {
		n = std::max(1, std::min((int) Voices::MAX_CH, n));
		if (n == voices.channels) return;
		voices.channels = n;
		for (int ch = n; ch < Voices::MAX_CH; ch++) {
			voices.key[ch] = -1;
			voices.gate[ch] = voices.trig[ch] = false;
		}
		voices.next %= n;
	}

	// Everything off (new image, or stopped).
	void clear() {
		voices.update(cr, 0);
		for (int ch = 0; ch < Voices::MAX_CH; ch++) voices.key[ch] = -1;
		topGate = topTrig = false;
		topLine = -1;
		numCrossings = 0;
	}

	// scene may be null (no image); active = false gates everything off.
	void process(const Scene* scene, float x, bool active, float merge) {
		int n = (scene && active) ? scene->crossings(x, cr, Voices::MAX_CH, merge) : 0;
		numCrossings = n;
		voices.update(cr, n);
		topTrig = false;
		if (n > 0) {
			topY = cr[0].y;
			if (!topGate || cr[0].line != topLine) topTrig = true;
			topLine = cr[0].line;
			topGate = true;
		}
		else {
			topGate = false;
			topLine = -1;
		}
	}
};

} // namespace scan
