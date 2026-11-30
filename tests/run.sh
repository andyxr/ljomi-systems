#!/bin/sh
# Build and run the offline tests (no Rack needed). Run from the repo root in an MSYS2 MinGW64 shell.
# One block per module; tests write their renders to tests/out/.
set -e
mkdir -p tests/out

# Tracker: Flux engine and chaining
g++ -std=c++17 -O2 -Wall -Isrc -Isrc/tracker tests/tracker/flux_test.cpp src/tracker/WavLoad.cpp -o tests/out/tracker_test
./tests/out/tracker_test
