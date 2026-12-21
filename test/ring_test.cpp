// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - tests for the ring buffer and the drift reader: a writer and a reader running on clocks that
// differ by +/-0.2 % must keep a steady delay, with no gaps, and pass the sound through intact.
#include "ring.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace streamtap;

static int failures = 0;
#define CHECK(cond, ...)                                                                                                     \
	do                                                                                                                      \
	{                                                                                                                       \
		if (!(cond))                                                                                                        \
		{                                                                                                                   \
			std::printf ("FAIL line %d: ", __LINE__);                                                                         \
			std::printf (__VA_ARGS__);                                                                                      \
			std::printf ("\n");                                                                                             \
			++failures;                                                                                                     \
		}                                                                                                                   \
	} while (0)

static void basicRing ()
{
	StereoRing r (8);
	float L[10], R[10];
	for (int i = 0; i < 10; ++i)
	{
		L[i] = (float)i;
		R[i] = (float)-i;
	}
	CHECK (r.push (L, R, 10) == 8, "push should stop when full");
	CHECK (r.available () == 8, "available after fill");
	float a, b;
	CHECK (r.popFrame (a, b) && a == 0 && b == 0, "first frame");
	r.dropTo (2);
	CHECK (r.available () == 2, "dropTo");
	CHECK (r.popFrame (a, b) && a == 6 && b == -6, "frame after drop, got %f", a);
	r.clear ();
	CHECK (!r.popFrame (a, b), "empty after clear");
}

// Writer at 48000 Hz in blocks of `block`; reader in blocks of 480 at 48000 * (1 + drift).
static void driftRun (double drift, size_t block)
{
	const double sr = 48000;
	StereoRing ring (1 << 16);
	const size_t target = 480 + block + 480;
	DriftReader reader (ring, target);
	std::vector<float> L (block), R (block), out (480 * 2);

	double tWrite = 0, tRead = 0, phase = 0;
	const double readPeriod = 480 / (sr * (1 + drift));
	const double writePeriod = block / sr;
	size_t real = 0, silentBlocks = 0, blocks = 0;
	size_t minFill = SIZE_MAX, maxFill = 0;
	double maxJump = 0;
	float last = 0;
	bool started = false;

	for (double t = 0; t < 120.0; t = std::min (tWrite, tRead))
	{
		if (tWrite <= tRead)
		{
			for (size_t i = 0; i < block; ++i)
			{
				L[i] = (float)std::sin (phase); // 100 Hz sine: jumps between samples stay tiny
				R[i] = -L[i];
				phase += 2 * 3.14159265358979 * 100 / sr;
			}
			ring.push (L.data (), R.data (), block);
			tWrite += writePeriod;
		}
		else
		{
			const size_t got = reader.render (out.data (), 480);
			++blocks;
			if (got == 0 && started)
				++silentBlocks;
			if (got)
			{
				for (size_t i = 0; i < 480; ++i)
				{
					if (started)
						maxJump = std::max (maxJump, (double)std::fabs (out[i * 2] - last));
					last = out[i * 2];
					started = true;
					if (std::fabs (out[i * 2] + out[i * 2 + 1]) > 1e-5f)
						maxJump = 99; // left and right must stay paired
				}
				real += got;
			}
			if (t > 10.0) // after settling
			{
				minFill = std::min (minFill, ring.available ());
				maxFill = std::max (maxFill, ring.available ());
			}
			tRead += readPeriod;
		}
	}
	std::printf ("drift %+.1f%%, block %4zu: fill %zu..%zu (target %zu), gaps %zu of %zu, max step %.4f\n", drift * 100,
	             block, minFill, maxFill, target, silentBlocks, blocks, maxJump);
	CHECK (silentBlocks == 0, "no gaps after start (drift %f, block %zu)", drift, block);
	CHECK (maxFill < target * 2, "fill stays bounded");
	CHECK (minFill > 0, "never runs dry");
	CHECK (maxJump < 0.02, "sound is continuous, max step %f", maxJump); // a 100 Hz sine moves < 0.0131 per sample
	(void)real;
}

static void stopAndRestart ()
{
	StereoRing ring (1 << 12);
	DriftReader reader (ring, 1000);
	std::vector<float> out (256 * 2), L (256, 0.5f), R (256, 0.5f);
	CHECK (reader.render (out.data (), 256) == 0, "silent while waiting");
	for (int i = 0; i < 5; ++i)
		ring.push (L.data (), R.data (), 256);
	CHECK (reader.render (out.data (), 256) == 256, "plays once the delay is filled");
	for (int i = 0; i < 10; ++i)
		reader.render (out.data (), 256); // DAW stopped sending: runs dry
	CHECK (reader.render (out.data (), 256) == 0, "silence after running dry");
	CHECK (out[0] == 0 && out[511] == 0, "silence is zeros");
	for (int i = 0; i < 5; ++i)
		ring.push (L.data (), R.data (), 256);
	CHECK (reader.render (out.data (), 256) == 256, "resumes");
}

int main ()
{
	basicRing ();
	stopAndRestart ();
	for (double drift : {-0.002, 0.0, 0.002})
		for (size_t block : {64, 512, 2048})
			driftRun (drift, block);
	std::printf (failures ? "%d FAILED\n" : "all tests passed\n", failures);
	return failures ? 1 : 0;
}
