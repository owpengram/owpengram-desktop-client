/*
This file is part of OwpenGram Desktop,
a Telegram Desktop fork.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "calls/calls_screen_audio.h"

#ifdef Q_OS_WIN
#include "webrtc/webrtc_create_adm.h"

#include <api/scoped_refptr.h>
#include <api/task_queue/default_task_queue_factory.h>
#include <api/task_queue/task_queue_factory.h>
#include <modules/audio_device/include/audio_device.h>
#endif // Q_OS_WIN

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace Calls {
namespace {

#ifdef Q_OS_WIN

class LoopbackScreenAudioCapture final
	: public Webrtc::SystemAudioCapture
	, public webrtc::AudioTransport {
public:
	explicit LoopbackScreenAudioCapture(
		Webrtc::SystemAudioSamplesCallback callback);
	~LoopbackScreenAudioCapture() override;

	[[nodiscard]] bool valid() const;

	void start() override;
	void stop() override;

private:
	int32_t RecordedDataIsAvailable(
		const void *audioSamples,
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		uint32_t totalDelayMS,
		int32_t clockDrift,
		uint32_t currentMicLevel,
		bool keyPressed,
		uint32_t &newMicLevel) override;
	int32_t NeedMorePlayData(
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		void *audioSamples,
		size_t &nSamplesOut,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) override;
	void PullRenderData(
		int bits_per_sample,
		int sample_rate,
		size_t number_of_channels,
		size_t number_of_frames,
		void *audio_data,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) override;

	Webrtc::SystemAudioSamplesCallback _callback;
	std::unique_ptr<webrtc::TaskQueueFactory> _taskQueueFactory;
	Webrtc::AudioDeviceModulePtr _adm;
	bool _started = false;

	// For the log: what was captured since start().
	std::atomic<int64_t> _frames = 0;
	std::atomic<int> _peak = 0;

};

LoopbackScreenAudioCapture::LoopbackScreenAudioCapture(
	Webrtc::SystemAudioSamplesCallback callback)
: _callback(std::move(callback))
, _taskQueueFactory(webrtc::CreateDefaultTaskQueueFactory())
, _adm(Webrtc::CreateLoopbackAudioDeviceModule(_taskQueueFactory.get())) {
}

LoopbackScreenAudioCapture::~LoopbackScreenAudioCapture() {
	stop();
	if (_adm) {
		_adm->Terminate();
	}
}

bool LoopbackScreenAudioCapture::valid() const {
	return (_adm != nullptr);
}

void LoopbackScreenAudioCapture::start() {
	if (!_adm || _started) {
		return;
	}
	_frames = 0;
	_peak = 0;
	_adm->RegisterAudioCallback(this);
	if (_adm->InitRecording() == 0 && _adm->StartRecording() == 0) {
		_started = true;
		LOG(("Calls: Screen audio loopback capture started."));
	} else {
		LOG(("Calls: Could not start screen audio loopback capture."));
		_adm->RegisterAudioCallback(nullptr);
	}
}

void LoopbackScreenAudioCapture::stop() {
	if (!_adm || !_started) {
		return;
	}
	_started = false;
	_adm->StopRecording();
	_adm->RegisterAudioCallback(nullptr);
	LOG(("Calls: Screen audio loopback capture stopped, "
		"%1 ms captured, peak %2."
		).arg(_frames.load() / 48
		).arg(_peak.load()));
}

int32_t LoopbackScreenAudioCapture::RecordedDataIsAvailable(
		const void *audioSamples,
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		uint32_t totalDelayMS,
		int32_t clockDrift,
		uint32_t currentMicLevel,
		bool keyPressed,
		uint32_t &newMicLevel) {
	// The device module records 48 kHz stereo s16, nBytesPerSample being
	// the size of a whole (two channel) frame.
	const auto bytes = static_cast<const uint8_t*>(audioSamples);
	if (nBytesPerSample == nChannels * sizeof(int16_t)) {
		auto peak = 0;
		for (auto i = size_t(); i != nSamples * nChannels; ++i) {
			auto sample = int16_t();
			memcpy(&sample, bytes + i * sizeof(int16_t), sizeof(int16_t));
			peak = std::max(peak, std::abs(int(sample)));
		}
		if (peak > _peak.load()) {
			_peak = peak;
		}
	}
	_frames += int64_t(nSamples);
	_callback(std::vector<uint8_t>(bytes, bytes + nSamples * nBytesPerSample));
	newMicLevel = currentMicLevel;
	return 0;
}

int32_t LoopbackScreenAudioCapture::NeedMorePlayData(
		size_t nSamples,
		size_t nBytesPerSample,
		size_t nChannels,
		uint32_t samplesPerSec,
		void *audioSamples,
		size_t &nSamplesOut,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
	nSamplesOut = 0;
	return 0;
}

void LoopbackScreenAudioCapture::PullRenderData(
		int bits_per_sample,
		int sample_rate,
		size_t number_of_channels,
		size_t number_of_frames,
		void *audio_data,
		int64_t *elapsed_time_ms,
		int64_t *ntp_time_ms) {
}

#endif // Q_OS_WIN

} // namespace

bool ScreenAudioCaptureSupported() {
#ifdef Q_OS_WIN
	return Webrtc::LoopbackAudioCaptureSupported();
#else // Q_OS_WIN
	return Webrtc::SystemAudioCaptureSupported();
#endif // Q_OS_WIN
}

std::unique_ptr<Webrtc::SystemAudioCapture> CreateScreenAudioCapture(
		Webrtc::SystemAudioSamplesCallback callback) {
#ifdef Q_OS_WIN
	auto result = std::make_unique<LoopbackScreenAudioCapture>(
		std::move(callback));
	if (!result->valid()) {
		LOG(("Calls: Could not create screen audio loopback capture."));
		return nullptr;
	}
	return result;
#else // Q_OS_WIN
	return Webrtc::CreateSystemAudioCapture(std::move(callback));
#endif // Q_OS_WIN
}

} // namespace Calls
