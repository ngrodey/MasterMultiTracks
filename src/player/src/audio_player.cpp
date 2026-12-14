// src/player — MM-T23 integrated JUCE audio player + lock-free real-time FFT tap.
#include "mm/player/AudioPlayer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
#include <juce_events/juce_events.h>

namespace mm::player
{
namespace
{
constexpr int kRingSize = 8192; // power of 2
constexpr int kRingMask = kRingSize - 1;
constexpr int kFftSize  = 4096; // 85 ms @ 48 kHz -> 11.7 Hz/bin sub-bass resolution
constexpr float kFloorDb = -100.0f;

// Fast in-place iterative Cooley-Tukey radix-2 FFT (zero external deps).
void fftRadix2(float* re, float* im, int n) noexcept
{
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }

    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * std::numbers::pi / static_cast<double>(len);
        const float wlenRe = static_cast<float>(std::cos(ang));
        const float wlenIm = static_cast<float>(std::sin(ang));
        const int half = len >> 1;
        for (int i = 0; i < n; i += len)
        {
            float wRe = 1.0f;
            float wIm = 0.0f;
            for (int j = 0; j < half; ++j)
            {
                const int u = i + j;
                const int v = u + half;
                const float vr = re[v] * wRe - im[v] * wIm;
                const float vi = re[v] * wIm + im[v] * wRe;
                re[v] = re[u] - vr;
                im[v] = im[u] - vi;
                re[u] += vr;
                im[u] += vi;
                const float nextRe = wRe * wlenRe - wIm * wlenIm;
                wIm = wRe * wlenIm + wIm * wlenRe;
                wRe = nextRe;
            }
        }
    }
}

const std::array<float, kFftSize>& hannWindow() noexcept
{
    static const std::array<float, kFftSize> w = []()
    {
        std::array<float, kFftSize> a{};
        for (int k = 0; k < kFftSize; ++k)
            a[static_cast<std::size_t>(k)] =
                static_cast<float>(0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * static_cast<double>(k) / static_cast<double>(kFftSize))));
        return a;
    }();
    return w;
}

double hannCoherentRefSq() noexcept
{
    static const double refSq = []()
    {
        double sum = 0.0;
        for (float v : hannWindow())
            sum += static_cast<double>(v);
        return (sum * 0.5) * (sum * 0.5);
    }();
    return refSq;
}
} // namespace

// ============================================================================
// LiveAudioTapSource — taps pre-volume PCM from transport_, then applies volume.
// Lock-free SPSC ring buffer safe between audio thread and UI timer thread.
// ============================================================================
class AudioPlayer::LiveAudioTapSource : public juce::AudioSource
{
public:
    explicit LiveAudioTapSource(juce::AudioSource* upstream) : upstream_(upstream)
    {
        ring_.fill(0.0f);
    }

    void setUpstream(juce::AudioSource* s) noexcept { upstream_ = s; }
    void setGain(float g) noexcept { gain_.store(std::clamp(g, 0.0f, 1.0f), std::memory_order_relaxed); }

    void resetTap() noexcept
    {
        generation_.fetch_add(1, std::memory_order_acq_rel);
        samplesCaptured_.store(0, std::memory_order_release);
        writePos_.store(0, std::memory_order_release);
        ring_.fill(0.0f);
    }

    std::uint64_t generation() const noexcept
    {
        return generation_.load(std::memory_order_acquire);
    }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override
    {
        sampleRate_.store(sampleRate > 0.0 ? sampleRate : 48000.0, std::memory_order_release);
        if (upstream_ != nullptr)
            upstream_->prepareToPlay(samplesPerBlockExpected, sampleRate);
    }

    void releaseResources() override
    {
        if (upstream_ != nullptr)
            upstream_->releaseResources();
    }

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        if (upstream_ == nullptr)
        {
            info.clearActiveBufferRegion();
            return;
        }

        upstream_->getNextAudioBlock(info);

        const int numSamples = info.numSamples;
        const int numCh = info.buffer != nullptr ? info.buffer->getNumChannels() : 0;
        if (numSamples > 0 && numCh > 0)
        {
            // Tap pre-volume mono sum into ring buffer so EQ always reflects true track dBFS.
            std::uint64_t wp = writePos_.load(std::memory_order_relaxed);
            const float* ch0 = info.buffer->getReadPointer(0, info.startSample);
            const float* ch1 = numCh > 1 ? info.buffer->getReadPointer(1, info.startSample) : nullptr;
            for (int i = 0; i < numSamples; ++i)
            {
                const float mono = ch1 != nullptr ? 0.5f * (ch0[i] + ch1[i]) : ch0[i];
                ring_[static_cast<std::size_t>(wp & kRingMask)] = mono;
                ++wp;
            }
            writePos_.store(wp, std::memory_order_release);
            samplesCaptured_.fetch_add(static_cast<std::uint64_t>(numSamples), std::memory_order_release);

            // Apply user speaker volume AFTER tapping the analyzer signal.
            const float g = gain_.load(std::memory_order_relaxed);
            if (std::abs(g - 1.0f) > 1e-4f)
                info.buffer->applyGain(info.startSample, numSamples, g);
        }
    }

    bool computeSpectrum256(std::array<float, 256>& outDb) const
    {
        const std::uint64_t captured = samplesCaptured_.load(std::memory_order_acquire);
        if (captured < 256)
            return false;

        const double sr = sampleRate_.load(std::memory_order_acquire);
        if (sr <= 0.0)
            return false;

        const std::uint64_t wp = writePos_.load(std::memory_order_acquire);
        const auto& win = hannWindow();
        std::array<float, kFftSize> re{};
        std::array<float, kFftSize> im{};

        const std::uint64_t avail = std::min<std::uint64_t>(captured, static_cast<std::uint64_t>(kFftSize));
        const std::uint64_t startPos = wp - avail;
        const int pad = kFftSize - static_cast<int>(avail);
        for (int k = 0; k < kFftSize; ++k)
        {
            float s = 0.0f;
            if (k >= pad)
            {
                const std::uint64_t idx = startPos + static_cast<std::uint64_t>(k - pad);
                s = ring_[static_cast<std::size_t>(idx & kRingMask)];
            }
            re[static_cast<std::size_t>(k)] = s * win[static_cast<std::size_t>(k)];
            im[static_cast<std::size_t>(k)] = 0.0f;
        }

        fftRadix2(re.data(), im.data(), kFftSize);

        constexpr int half = kFftSize / 2;
        const double refSq = hannCoherentRefSq();
        std::array<float, half + 1> binDb{};
        for (int b = 0; b <= half; ++b)
        {
            const double pr = static_cast<double>(re[static_cast<std::size_t>(b)]);
            const double pi = static_cast<double>(im[static_cast<std::size_t>(b)]);
            const double p = (b > 0 && b < half) ? 2.0 * (pr * pr + pi * pi) : (pr * pr + pi * pi);
            const double mag = std::sqrt(p / refSq);
            const float db = (mag > 1e-9) ? static_cast<float>(20.0 * std::log10(mag)) : kFloorDb;
            binDb[static_cast<std::size_t>(b)] = std::clamp(db, kFloorDb, 0.0f);
        }

        // Map onto 256 log-spaced bins from 20 Hz..20 kHz (exact SpectrumCanvas X-axis).
        const double fMin = 20.0;
        const double fMax = std::min(20000.0, sr * 0.5);
        const double ratio = fMax / fMin;
        const double binHz = sr / static_cast<double>(kFftSize);

        for (std::size_t i = 0; i < 256; ++i)
        {
            const double t0 = static_cast<double>(i) / 256.0;
            const double t1 = static_cast<double>(i + 1) / 256.0;
            const double f0 = fMin * std::pow(ratio, t0);
            const double f1 = fMin * std::pow(ratio, t1);
            const double fc = std::sqrt(f0 * f1);

            const double exactBin = fc / binHz;
            const int b0 = std::clamp(static_cast<int>(std::floor(f0 / binHz)), 1, half);
            const int b1 = std::clamp(static_cast<int>(std::ceil(f1 / binHz)), b0, half);

            if (b1 - b0 <= 1)
            {
                // Smooth linear interpolation in low frequencies where FFT bins are wider than log pixels.
                const int lo = std::clamp(static_cast<int>(std::floor(exactBin)), 1, half - 1);
                const float frac = static_cast<float>(std::clamp(exactBin - static_cast<double>(lo), 0.0, 1.0));
                outDb[i] = binDb[static_cast<std::size_t>(lo)] * (1.0f - frac)
                           + binDb[static_cast<std::size_t>(lo + 1)] * frac;
            }
            else
            {
                // RMS-like peak-weighted blend in high frequencies so transients and tonal lines stay crisp.
                float maxDb = kFloorDb;
                double linSum = 0.0;
                int cnt = 0;
                for (int b = b0; b <= b1; ++b)
                {
                    const float d = binDb[static_cast<std::size_t>(b)];
                    if (d > maxDb) maxDb = d;
                    linSum += std::pow(10.0, static_cast<double>(d) / 10.0);
                    ++cnt;
                }
                const float meanDb = (cnt > 0 && linSum > 0.0)
                                         ? static_cast<float>(10.0 * std::log10(linSum / static_cast<double>(cnt)))
                                         : kFloorDb;
                outDb[i] = std::clamp(0.65f * maxDb + 0.35f * meanDb, kFloorDb, 0.0f);
            }
        }
        return true;
    }

private:
    juce::AudioSource* upstream_ = nullptr;
    std::array<float, kRingSize> ring_{};
    std::atomic<std::uint64_t> writePos_{ 0 };
    std::atomic<std::uint64_t> samplesCaptured_{ 0 };
    std::atomic<std::uint64_t> generation_{ 1 };
    std::atomic<double> sampleRate_{ 48000.0 };
    std::atomic<float> gain_{ 0.85f };
};

// ============================================================================
// ShutdownGuard
// ============================================================================
struct AudioPlayer::ShutdownGuard : public juce::DeletedAtShutdown
{
    AudioPlayer* owner = nullptr;
    explicit ShutdownGuard(AudioPlayer* o) : owner(o) {}
    ~ShutdownGuard() override
    {
        if (owner != nullptr)
            owner->onJuceShutdown();
    }
};

AudioPlayer::AudioPlayer() = default;

AudioPlayer::~AudioPlayer()
{
    if (shutdownGuard_ != nullptr)
    {
        auto* guard = shutdownGuard_;
        shutdownGuard_ = nullptr;
        guard->owner = nullptr;
        delete guard;
    }
    shutdown();
}

void AudioPlayer::onJuceShutdown()
{
    shutdownGuard_ = nullptr;
    shutdown();
}

void AudioPlayer::clearLiveTap()
{
    if (tapSource_ != nullptr)
        tapSource_->resetTap();
}

std::uint64_t AudioPlayer::tapGeneration() const noexcept
{
    return tapSource_ != nullptr ? tapSource_->generation() : 0;
}

bool AudioPlayer::computeLiveSpectrum256(std::array<float, 256>& outDb) const
{
    if (!loaded_ || !isPlaying() || !hasHardwareDevice_ || tapSource_ == nullptr)
        return false;
    return tapSource_->computeSpectrum256(outDb);
}

void AudioPlayer::shutdown()
{
    playing_ = false;
    loaded_ = false;
    hasHardwareDevice_ = false;
    deviceInitialized_ = false;
    trackId_ = 0;
    currentPath_.clear();
    durationSec_ = 0.0;
    headlessPosSec_ = 0.0;

    if (deviceManager_ != nullptr)
    {
        if (sourcePlayer_ != nullptr)
            deviceManager_->removeAudioCallback(sourcePlayer_.get());
        deviceManager_->closeAudioDevice();
        deviceManager_.reset();
    }
    if (sourcePlayer_ != nullptr)
    {
        sourcePlayer_->setSource(nullptr);
        sourcePlayer_.reset();
    }
    if (tapSource_ != nullptr)
    {
        tapSource_->setUpstream(nullptr);
        tapSource_.reset();
    }
    if (transport_ != nullptr)
    {
        transport_->stop();
        transport_->setSource(nullptr);
        transport_.reset();
    }
    readerSource_.reset();
    formatManager_.reset();
}

void AudioPlayer::ensureAudioObjects()
{
    if (formatManager_ == nullptr)
    {
        formatManager_ = std::make_unique<juce::AudioFormatManager>();
        formatManager_->registerBasicFormats();
    }
    if (transport_ == nullptr)
        transport_ = std::make_unique<juce::AudioTransportSource>();
    if (tapSource_ == nullptr)
    {
        tapSource_ = std::make_unique<LiveAudioTapSource>(transport_.get());
        tapSource_->setGain(volume_);
    }
    if (sourcePlayer_ == nullptr)
    {
        sourcePlayer_ = std::make_unique<juce::AudioSourcePlayer>();
        sourcePlayer_->setSource(tapSource_.get());
    }
    if (shutdownGuard_ == nullptr && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        shutdownGuard_ = new ShutdownGuard(this);
}

void AudioPlayer::ensureAudioDeviceInitialized()
{
    if (deviceInitialized_)
        return;
    deviceInitialized_ = true;

    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
    {
        hasHardwareDevice_ = false;
        return;
    }

    ensureAudioObjects();
    deviceManager_ = std::make_unique<juce::AudioDeviceManager>();
    const auto err = deviceManager_->initialiseWithDefaultDevices(0, 2);
    if (err.isEmpty() && deviceManager_->getCurrentAudioDevice() != nullptr)
    {
        deviceManager_->addAudioCallback(sourcePlayer_.get());
        hasHardwareDevice_ = true;
    }
    else
    {
        deviceManager_.reset();
        hasHardwareDevice_ = false;
    }
}

bool AudioPlayer::loadTrack(std::int64_t trackId, const std::string& utf8Path)
{
    ensureAudioObjects();
    stop();
    if (transport_ != nullptr)
        transport_->setSource(nullptr);
    readerSource_.reset();
    clearLiveTap();
    loaded_ = false;
    trackId_ = 0;
    currentPath_.clear();
    durationSec_ = 0.0;
    headlessPosSec_ = 0.0;

    juce::File f(juce::String::fromUTF8(utf8Path.c_str()));
    if (!f.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager_->createReaderFor(f));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return false;

    const double sr = reader->sampleRate;
    durationSec_ = static_cast<double>(reader->lengthInSamples) / sr;
    readerSource_ = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);
    transport_->setSource(readerSource_.get(), 0, nullptr, sr);
    transport_->setGain(1.0f); // Volume applied in LiveAudioTapSource after tapping pre-volume PCM.
    tapSource_->setGain(volume_);

    loaded_ = true;
    trackId_ = trackId;
    currentPath_ = utf8Path;
    return true;
}

void AudioPlayer::unload()
{
    stop();
    if (transport_ != nullptr)
        transport_->setSource(nullptr);
    readerSource_.reset();
    clearLiveTap();
    loaded_ = false;
    trackId_ = 0;
    currentPath_.clear();
    durationSec_ = 0.0;
    headlessPosSec_ = 0.0;
}

void AudioPlayer::play()
{
    if (!loaded_)
        return;
    const bool firstDeviceInit = !deviceInitialized_;
    const double savedPos = headlessPosSec_;
    ensureAudioDeviceInitialized();
    if (firstDeviceInit && hasHardwareDevice_ && transport_ != nullptr && savedPos > 0.0)
        transport_->setPosition(std::clamp(savedPos, 0.0, std::max(0.0, durationSec_)));

    clearLiveTap();
    playing_ = true;
    if (hasHardwareDevice_ && transport_ != nullptr)
        transport_->start();
}

void AudioPlayer::pause()
{
    playing_ = false;
    if (hasHardwareDevice_ && transport_ != nullptr)
    {
        headlessPosSec_ = transport_->getCurrentPosition();
        transport_->stop();
    }
}

void AudioPlayer::stop()
{
    playing_ = false;
    headlessPosSec_ = 0.0;
    clearLiveTap();
    if (hasHardwareDevice_ && transport_ != nullptr)
    {
        transport_->stop();
        transport_->setPosition(0.0);
    }
}

void AudioPlayer::togglePlayPause()
{
    if (isPlaying())
        pause();
    else
        play();
}

void AudioPlayer::seekSeconds(double seconds)
{
    const double clamped = std::clamp(seconds, 0.0, std::max(0.0, durationSec_));
    headlessPosSec_ = clamped;
    clearLiveTap();
    if (loaded_ && transport_ != nullptr)
        transport_->setPosition(clamped);
}

void AudioPlayer::setVolume(float gain01)
{
    volume_ = std::clamp(gain01, 0.0f, 1.0f);
    if (tapSource_ != nullptr)
        tapSource_->setGain(volume_);
}

bool AudioPlayer::isPlaying() const noexcept
{
    if (!playing_ || !loaded_)
        return false;
    if (hasHardwareDevice_ && transport_ != nullptr && transport_->hasStreamFinished())
        return false;
    return true;
}

double AudioPlayer::positionSeconds() const noexcept
{
    if (!loaded_)
        return 0.0;
    if (hasHardwareDevice_ && transport_ != nullptr)
        return transport_->getCurrentPosition();
    return headlessPosSec_;
}

void AudioPlayer::tickHeadless(double deltaSeconds) noexcept
{
    if (!loaded_ || !playing_ || hasHardwareDevice_ || deltaSeconds <= 0.0)
        return;
    headlessPosSec_ += deltaSeconds;
    if (headlessPosSec_ >= durationSec_)
    {
        headlessPosSec_ = durationSec_;
        playing_ = false;
    }
}

} // namespace mm::player
