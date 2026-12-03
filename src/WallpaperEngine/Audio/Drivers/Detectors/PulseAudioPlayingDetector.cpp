#include "PulseAudioPlayingDetector.h"
#include "WallpaperEngine/Audio/Drivers/PulseAudioContext.h"
#include "WallpaperEngine/Logging/Log.h"

#include <chrono>
#include <thread>
#include <unistd.h>

namespace WallpaperEngine::Audio::Drivers::Detectors {
void sinkInputInfoCallback (pa_context* context, const pa_sink_input_info* info, int eol, void* userdata) {
    auto* detector = static_cast<PulseAudioPlayingDetector*> (userdata);

    if (info == nullptr) {
	return;
    }

    if (info->proplist == nullptr) {
	return;
    }

    // get processid
    const char* value = pa_proplist_gets (info->proplist, PA_PROP_APPLICATION_PROCESS_ID);

    if (value && strtol (value, nullptr, 10) != getpid () && pa_cvolume_avg (&info->volume) != PA_VOLUME_MUTED) {
	detector->setIsPlaying (true);
    }
}

void defaultSinkInfoCallback (pa_context* context, const pa_server_info* info, void* userdata) {
    if (info == nullptr) {
	return;
    }

    if (pa_operation* op = pa_context_get_sink_input_info_list (context, sinkInputInfoCallback, userdata)) {
	pa_operation_unref (op);
    }
}

PulseAudioPlayingDetector::PulseAudioPlayingDetector (
    Application::ApplicationContext& appContext,
    const Render::Drivers::Detectors::FullScreenDetector& fullscreenDetector
) : AudioPlayingDetector (appContext, fullscreenDetector) {
    this->m_mainloop = pa_mainloop_new ();
    this->m_mainloopApi = pa_mainloop_get_api (this->m_mainloop);
    this->m_context = pa_context_new (this->m_mainloopApi, "wallpaperengine");

    if (pa_context_connect (this->m_context, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0
	|| !waitForPulseAudioContext (this->m_mainloop, this->m_context)) {
	sLog.error ("PulseAudio connection failed. Audio playback detection is disabled");

	pa_context_disconnect (this->m_context);
	pa_context_unref (this->m_context);
	this->m_context = nullptr;
    }
}

PulseAudioPlayingDetector::~PulseAudioPlayingDetector () {
    if (this->m_context) {
	pa_context_disconnect (this->m_context);
	pa_context_unref (this->m_context);
    }

    if (this->m_mainloop) {
	pa_mainloop_free (this->m_mainloop);
    }
}

void PulseAudioPlayingDetector::update () {
    if (!this->getApplicationContext ().settings.audio.automute) {
	return this->setIsPlaying (false);
    }
    if (this->getFullscreenDetector ().anythingFullscreen ()) {
	return this->setIsPlaying (true);
    }

    // reset playing state
    this->setIsPlaying (false);

    // no server to ask, or it went away since
    if (this->m_context == nullptr || pa_context_get_state (this->m_context) != PA_CONTEXT_READY) {
	return;
    }

    // start discovery of sinks
    pa_operation* op = pa_context_get_server_info (this->m_context, defaultSinkInfoCallback, this);

    if (op == nullptr) {
	return;
    }

    // wait until all the operations are done, but never stall the render loop on an unresponsive server
    const auto deadline = std::chrono::steady_clock::now () + std::chrono::milliseconds (250);

    while (pa_operation_get_state (op) == PA_OPERATION_RUNNING && std::chrono::steady_clock::now () < deadline) {
	if (pa_mainloop_iterate (this->m_mainloop, 0, nullptr) < 0) {
	    break;
	}
	if (pa_operation_get_state (op) == PA_OPERATION_RUNNING) {
	    std::this_thread::sleep_for (std::chrono::milliseconds (1));
	}
    }

    if (pa_operation_get_state (op) == PA_OPERATION_RUNNING) {
	pa_operation_cancel (op);
    }

    pa_operation_unref (op);
}
} // namespace WallpaperEngine::Audio::Drivers::Detectors