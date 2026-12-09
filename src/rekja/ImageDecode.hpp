#pragma once
// Image file bytes -> 8-bit RGBA, via stb_image (PNG, JPEG, BMP, GIF first frame, TGA, PSD, PNM). No Rack dependency.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace scan {

struct Rgba {
	int w = 0, h = 0;
	std::vector<uint8_t> px; // w * h * 4
};

// False (and err set) when the bytes are not an image stb_image can read.
bool decodeImage(const uint8_t* data, size_t size, Rgba& out, std::string* err = nullptr);

// Box-downscale by the same integer factor toGray uses for maxDim, so preview pixels line up with the scene.
Rgba shrinkRgba(const Rgba& in, int maxDim);

} // namespace scan
