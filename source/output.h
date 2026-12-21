// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - plays the DAW's audio on a Windows output device in the background.
#pragma once
#include "ring.h"
#include "status.h"

#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace streamtap {

class Output
{
public:
	explicit Output (std::shared_ptr<Status> status);
	~Output ();

	// Main thread (from setActive). Starts or stops the background output thread.
	// maxBlock is the largest number of frames the DAW sends at once; it sets the delay.
	void start (double sampleRate, int maxBlock);
	void stop ();

	// Audio thread. Never blocks.
	void push (const float* L, const float* R, size_t n) { ring.push (L, R, n); }

private:
	void run (unsigned sampleRate); // platform file: output_wasapi.cpp or output_null.cpp

	std::shared_ptr<Status> status;
	StereoRing ring;
	std::thread worker;
	std::atomic<bool> quit {false};
	std::atomic<size_t> maxBlock {1024};
};

// Case-insensitive "does deviceName contain wanted".
bool nameMatches (const std::string& deviceName, const std::string& wanted);

} // namespace streamtap
