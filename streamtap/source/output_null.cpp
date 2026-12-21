// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - stand-in output for non-Windows builds (used only to build and validate the
// plugin on Linux/macOS). It reads the ring in real time and discards the audio.
#include "output.h"

#include <chrono>
#include <vector>

namespace streamtap {

void Output::run (unsigned sampleRate)
{
	const size_t block = sampleRate / 100; // 10 ms
	const size_t target = block + maxBlock.load ();
	DriftReader reader (ring, target);
	std::vector<float> scratch (block * 2);
	status->setDevice ("No output (Windows only)");
	status->rate = sampleRate;
	status->delayMs = (unsigned)(target * 1000 / sampleRate);
	auto next = std::chrono::steady_clock::now ();
	while (!quit)
	{
		const size_t real = reader.render (scratch.data (), block);
		status->state = (int)(real ? State::Playing : State::Waiting);
		next += std::chrono::milliseconds (10);
		std::this_thread::sleep_until (next);
	}
}

} // namespace streamtap
