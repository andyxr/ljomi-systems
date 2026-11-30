// Ljomi Tracker - chaining several units into one player (no Rack dependency, unit-testable).
//
// A Tracker with another Tracker touching its left side follows it: it takes that unit's master clock
// and numbers its lanes 7-12 (or 13-18 for a third unit). Rack's expander messages arrive one frame late,
// so each unit sends the clock it will use on the *next* frame. The leader applies its own transport
// controls after rendering, so a unit directly right of the leader is sample-exact; one further along
// lags by a sample on discrete events (seek, play) and is exact again once its crossfade ends.
#pragma once
#include "FluxEngine.hpp"
#include <cstdint>
#include <limits>

namespace tapejam {

static const int MAX_UNITS = 3; // 18 lanes; a 4th unit in a row starts a new chain

// Left -> right, every frame.
struct ChainDown {
	int64_t frame = std::numeric_limits<int64_t>::min(); // sender's frame; stale messages are ignored
	int unit = 0;       // sender's unit index (0 = leader)
	double t = 0.0;     // master position for the receiver's frame
	uint32_t seekSeq = 0;
	bool playing = false;
	double speed = 1.0;
	double beatLen = 0.5, offset = 0.0;
	double chainMax = 0.0; // longest stem in the whole chain
	// Display only.
	bool loop = false, clock = false, sync = false;
	double bpm = 120.0;
};

// Right -> left, every frame.
struct ChainUp {
	int64_t frame = std::numeric_limits<int64_t>::min();
	bool following = false; // the sender follows the receiver
	double chainMax = 0.0;  // longest stem in the sender and everything right of it
	// Transport presses on followers, passed on to the leader.
	bool play = false, reset = false, seek = false;
	float seekFrac = 0.f;
};

struct Transport {
	Lane* lanes = nullptr;
	int numLanes = 0;
	double t = 0.0; // master (Flux) position, seconds of stem time
	bool playing = false;
	float runGain = 0.f;
	double speed = 1.0;
	uint32_t seekSeq = 0; // bumped by every seek; a follower seeks when its leader's changes
	bool following = false;
	uint32_t leaderSeq = 0;

	void seekTo(double newT) {
		for (int i = 0; i < numLanes; i++)
			lanes[i].seek(t, newT);
		t = newT;
		seekSeq++;
	}

	// Start of a follower's frame: adopt the clock its left neighbour sent last frame.
	void follow(const ChainDown& in) {
		if (!following || in.seekSeq != leaderSeq)
			seekTo(in.t); // crossfades, and cancels held effects like any seek
		else
			t = in.t;
		following = true;
		leaderSeq = in.seekSeq;
		playing = in.playing;
		speed = in.speed;
	}

	// No leader any more: stand alone, stopped (two unsynced players drifting apart sounds like a bug).
	void unfollow() {
		if (following)
			playing = false;
		following = false;
	}

	void rampGain(float ramp) {
		runGain = playing ? std::min(1.f, runGain + ramp) : std::max(0.f, runGain - ramp);
	}

	// After rendering. Only a leader stops or loops; a follower's t is just a prediction for the next unit.
	void advance(double sr, double chainMax, bool loop) {
		if (playing || runGain > 0.f)
			t += speed / sr;
		if (!following && playing && chainMax > 0.0 && t >= chainMax) {
			if (loop)
				seekTo(std::fmod(t, chainMax)); // keeps the overshoot so the loop length is exact
			else
				playing = false;
		}
	}

	// Leader, after advance(): transport controls (local, or passed on from followers).
	void control(bool play, bool reset, bool seek, float seekFrac, double chainMax) {
		if (play) {
			playing = !playing;
			if (playing && chainMax > 0.0 && t >= chainMax)
				seekTo(0.0);
		}
		if (reset)
			seekTo(0.0);
		if (seek)
			seekTo(seekFrac * chainMax);
	}
};

} // namespace tapejam
