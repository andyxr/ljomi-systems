// stb_image compiled privately (STB_IMAGE_STATIC): its symbols stay inside this file, so they can't clash with
// another copy in Rack or another plugin.
#include "ImageDecode.hpp"
#include <climits>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized" // reported at inlining, past the system_header guard
#endif
#include "stb_image_private.h"

namespace scan {

bool decodeImage(const uint8_t* data, size_t size, Rgba& out, std::string* err) {
	if (!data || size == 0 || size > (size_t) INT_MAX) {
		if (err) *err = "empty file";
		return false;
	}
	int w = 0, h = 0, ch = 0;
	uint8_t* px = stbi_load_from_memory(data, (int) size, &w, &h, &ch, 4);
	if (!px) {
		if (err) *err = stbi_failure_reason() ? stbi_failure_reason() : "unknown format";
		return false;
	}
	out.w = w;
	out.h = h;
	out.px.assign(px, px + (size_t) w * h * 4);
	stbi_image_free(px);
	return true;
}

Rgba shrinkRgba(const Rgba& in, int maxDim) {
	int s = 1;
	while ((in.w > in.h ? in.w : in.h) / s > maxDim)
		s++;
	Rgba o;
	o.w = in.w / s;
	o.h = in.h / s;
	o.px.assign((size_t) o.w * o.h * 4, 0);
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			unsigned sum[4] = {0, 0, 0, 0};
			for (int j = 0; j < s; j++)
				for (int i = 0; i < s; i++) {
					const uint8_t* p = &in.px[((size_t) (y * s + j) * in.w + (x * s + i)) * 4];
					for (int k = 0; k < 4; k++) sum[k] += p[k];
				}
			for (int k = 0; k < 4; k++) o.px[((size_t) y * o.w + x) * 4 + k] = (uint8_t) (sum[k] / (s * s));
		}
	return o;
}

} // namespace scan
