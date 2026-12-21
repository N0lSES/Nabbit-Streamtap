// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - ring buffer and clock-drift reader.
// The DAW's audio thread writes, the output thread reads. Nothing here allocates or locks
// after construction, so it is safe to use on the audio thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace streamtap {

// Single-producer / single-consumer queue of stereo float frames.
class StereoRing
{
public:
	explicit StereoRing (size_t framesPow2) : buf (framesPow2 * 2), mask (framesPow2 - 1) {}

	size_t capacity () const { return mask + 1; }
	size_t available () const
	{
		return (size_t)(writePos.load (std::memory_order_acquire) - readPos.load (std::memory_order_acquire));
	}

	// Producer. Frames that do not fit are dropped; returns how many were written.
	size_t push (const float* L, const float* R, size_t n)
	{
		const uint64_t w = writePos.load (std::memory_order_relaxed);
		const uint64_t r = readPos.load (std::memory_order_acquire);
		const size_t room = capacity () - (size_t)(w - r);
		n = std::min (n, room);
		for (size_t i = 0; i < n; ++i)
		{
			const size_t at = (size_t)((w + i) & mask) * 2;
			buf[at] = L[i];
			buf[at + 1] = R[i];
		}
		writePos.store (w + n, std::memory_order_release);
		return n;
	}

	// Consumer.
	bool popFrame (float& L, float& R)
	{
		const uint64_t r = readPos.load (std::memory_order_relaxed);
		if (writePos.load (std::memory_order_acquire) == r)
			return false;
		const size_t at = (size_t)(r & mask) * 2;
		L = buf[at];
		R = buf[at + 1];
		readPos.store (r + 1, std::memory_order_release);
		return true;
	}

	// Consumer: throw away the oldest frames so that `keep` remain.
	void dropTo (size_t keep)
	{
		const size_t avail = available ();
		if (avail > keep)
			readPos.fetch_add (avail - keep, std::memory_order_acq_rel);
	}

	// Consumer: throw everything away.
	void clear () { dropTo (0); }

private:
	std::vector<float> buf;
	const size_t mask;
	std::atomic<uint64_t> writePos {0}, readPos {0};
};

// Reads the ring for an output device. The DAW and the device run on separate clocks, so the
// queue slowly fills or empties. The fill level steers a tiny playback-speed change (at most
// 0.5 %, not audible) that keeps the delay constant, with linear interpolation between frames.
class DriftReader
{
public:
	DriftReader (StereoRing& r, size_t targetFrames) : ring (r), target ((double)std::max<size_t> (targetFrames, 64)) {}

	// Fills n interleaved stereo frames. Returns how many of them are real audio (the rest is silence).
	size_t render (float* out, size_t n)
	{
		const double avail = (double)ring.available ();

		if (waiting)
		{
			if (avail < target)
				return silence (out, n);
			ring.dropTo ((size_t)target);
			level = target;
			waiting = false;
			frac = 0;
			if (!ring.popFrame (cur[0], cur[1]))
				return silence (out, n);
			prev[0] = cur[0];
			prev[1] = cur[1];
		}
		else if (avail > target * 4 + 8192)
		{
			// The output stalled (or the DAW sent a burst): jump back to the normal delay.
			ring.dropTo ((size_t)target);
		}

		// Proportional + integral control of the smoothed fill level.
		level += (avail - level) * 0.02;
		const double err = std::clamp ((level - target) / target, -1.0, 1.0);
		integral = std::clamp (integral + err * 0.00002, -0.004, 0.004);
		const double ratio = 1.0 + std::clamp (err * 0.002 + integral, -0.005, 0.005);

		// Not enough audio for this block: the DAW stopped sending. Fade to silence and wait.
		if ((double)ring.available () < (double)n * ratio + 2)
		{
			waiting = true;
			return silence (out, n);
		}

		for (size_t i = 0; i < n; ++i)
		{
			while (frac >= 1.0)
			{
				prev[0] = cur[0];
				prev[1] = cur[1];
				ring.popFrame (cur[0], cur[1]);
				frac -= 1.0;
			}
			const float f = (float)frac;
			out[i * 2] = prev[0] + (cur[0] - prev[0]) * f;
			out[i * 2 + 1] = prev[1] + (cur[1] - prev[1]) * f;
			frac += ratio;
		}
		return n;
	}

private:
	size_t silence (float* out, size_t n)
	{
		std::fill (out, out + n * 2, 0.0f);
		return 0;
	}

	StereoRing& ring;
	const double target;
	double level = 0, frac = 0, integral = 0;
	float prev[2] = {0, 0}, cur[2] = {0, 0};
	bool waiting = true;
};

} // namespace streamtap
