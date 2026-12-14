// src/player — MM-T23 integrated audio player (PLAN §5 card MM-T23; spec WF
// REQ-WF-03, AC-WF-008). Plays primary member via JUCE AudioDeviceManager +
// AudioTransportSource with a pre-volume lock-free audio tap for live real-time
// 20 Hz..20 kHz FFT spectrum analysis; degrades gracefully to virtual clock in
// headless CI environments where no audio output device exists.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace mm::player
{

class AudioPlayer
{
public:
    AudioPlayer();
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // Load a track audio file (primary member of pair). Returns true on success.
    bool loadTrack(std::int64_t trackId, const std::string& utf8Path);
    void unload();

    void play();
    void pause();
    void stop();
    void togglePlayPause();
    void seekSeconds(double seconds);
    void setVolume(float gain01);

    bool isLoaded() const noexcept { return loaded_; }
    bool isPlaying() const noexcept;
    bool hasHardwareDevice() const noexcept { return hasHardwareDevice_; }
    std::int64_t currentTrackId() const noexcept { return trackId_; }
    std::string currentPath() const { return currentPath_; }
    double positionSeconds() const noexcept;
    double durationSeconds() const noexcept { return durationSec_; }
    float volume() const noexcept { return volume_; }

    // Monotonic counter incremented on load/unload/seek/stop so the live EQ
    // visualizer resets its peak-hold & ballistics instantaneously with zero lag.
    std::uint64_t tapGeneration() const noexcept;

    // Compute live real-time 256-bin log-spaced (20 Hz..20 kHz) spectrum in dBFS
    // from the exact audio samples currently playing through the audio device.
    // Returns true when fresh live playback samples are available.
    bool computeLiveSpectrum256(std::array<float, 256>& outDb) const;

    // Advance virtual playhead when running headlessly (no hardware audio device).
    void tickHeadless(double deltaSeconds) noexcept;

    // Release hardware device & JUCE audio objects cleanly before JUCE shutdown.
    void shutdown();

private:
    struct ShutdownGuard;
    class LiveAudioTapSource;
    void ensureAudioObjects();
    void ensureAudioDeviceInitialized();
    void clearLiveTap();
    void onJuceShutdown();

    std::unique_ptr<juce::AudioDeviceManager> deviceManager_;
    std::unique_ptr<juce::AudioSourcePlayer> sourcePlayer_;
    std::unique_ptr<LiveAudioTapSource> tapSource_;
    std::unique_ptr<juce::AudioTransportSource> transport_;
    std::unique_ptr<juce::AudioFormatManager> formatManager_;
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource_;
    ShutdownGuard* shutdownGuard_ = nullptr;

    bool deviceInitialized_ = false;
    bool hasHardwareDevice_ = false;
    bool loaded_ = false;
    bool playing_ = false;
    std::int64_t trackId_ = 0;
    std::string currentPath_;
    double durationSec_ = 0.0;
    double headlessPosSec_ = 0.0;
    float volume_ = 0.85f;
};

} // namespace mm::player
