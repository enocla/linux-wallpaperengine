#pragma once

#include <chrono>
#include <pulse/pulseaudio.h>
#include <thread>

namespace WallpaperEngine::Audio::Drivers {
/**
 * Runs the mainloop until the context is ready to use.
 *
 * Gives up when the context fails or terminates (the server refused us or went away) or when the server
 * does not answer within the timeout (a wedged pipewire-pulse accepts the socket but never replies).
 * Blocking on PA_CONTEXT_READY alone would hang the whole application before it draws anything.
 *
 * @return true if the context is ready, false if audio should be disabled
 */
inline bool waitForPulseAudioContext (
    pa_mainloop* mainloop, pa_context* context, const std::chrono::milliseconds timeout = std::chrono::seconds (5)
) {
    const auto deadline = std::chrono::steady_clock::now () + timeout;

    while (true) {
	const pa_context_state_t state = pa_context_get_state (context);

	if (state == PA_CONTEXT_READY) {
	    return true;
	}
	// UNCONNECTED counts as "good" for PulseAudio, but here it means pa_context_connect never got going
	if (!PA_CONTEXT_IS_GOOD (state) || state == PA_CONTEXT_UNCONNECTED) {
	    return false;
	}
	if (std::chrono::steady_clock::now () >= deadline) {
	    return false;
	}

	// non-blocking so the deadline is honored even when the server never answers
	if (pa_mainloop_iterate (mainloop, 0, nullptr) < 0) {
	    return false;
	}

	std::this_thread::sleep_for (std::chrono::milliseconds (10));
    }
}
} // namespace WallpaperEngine::Audio::Drivers
