#!/bin/sh
# Build and run the offline tests (no Rack needed). Run from the repo root: an MSYS2 MinGW64 shell on
# Windows (sh build.sh test gets you one), any shell on macOS.
# One block per module; tests write their renders to tests/out/.
set -e
mkdir -p tests/out

# The MSYS2 login shell that build.sh uses on Windows doesn't see the Windows PATH: fall back to the default Node install.
NODE=node
if ! command -v node >/dev/null 2>&1 && [ -x "/c/Program Files/nodejs/node.exe" ]; then
	NODE="/c/Program Files/nodejs/node.exe"
fi

# Tracker: Flux engine and chaining
g++ -std=c++17 -O2 -Wall -Isrc -Isrc/tracker tests/tracker/flux_test.cpp src/tracker/WavLoad.cpp -o tests/out/tracker_test
./tests/out/tracker_test

# Tracker: the generated skin header (src/tracker/TrackerSkin.hpp) builds against the Rack SDK. Same flags as the plugin.
g++ -std=c++11 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wsuggest-override -D_USE_MATH_DEFINES -Isrc -Idep/Rack-SDK/include -Idep/Rack-SDK/dep/include tests/tracker/skin_compile.cpp

# Vol: loudness map, routing, radio buttons, Flux return
g++ -std=c++17 -O2 -Wall -Isrc tests/vol/vol_test.cpp -o tests/out/vol_test
./tests/out/vol_test

# Rekja: image -> edges -> polylines -> crossings -> CV voices. Renders pictures and WAVs to tests/out/rekja_*.
# stb_image_write is third-party: its own TU, no warnings.
g++ -c -O2 -w -Idep/Rack-SDK/dep/include tests/rekja/stbw_impl.cpp -o tests/out/stbw_impl.o
g++ -std=c++11 -O2 -Wall -Isrc -Idep/Rack-SDK/dep/include -c src/rekja/ImageDecode.cpp -o tests/out/rekja_decode.o
g++ -std=c++11 -O2 -Wall -Isrc -Idep/Rack-SDK/dep/include tests/rekja/rekja_test.cpp tests/out/rekja_decode.o tests/out/stbw_impl.o -o tests/out/rekja_test
./tests/out/rekja_test

# Component library: gen_skin's C++ for the plugin's own controls (every control type) builds against the Rack SDK.
"$NODE" tools/gen_skin.mjs --components=tests/common/components.json --out=tests/out/CustomComponents.hpp
g++ -std=c++11 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wsuggest-override -D_USE_MATH_DEFINES -Isrc -Itests/out -Idep/Rack-SDK/include -Idep/Rack-SDK/dep/include tests/common/components_compile.cpp
