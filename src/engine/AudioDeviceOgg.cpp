#include "sakura/engine/AudioSystem.hpp"

#define MA_NO_FLAC
#define MA_NO_MP3
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef R
#undef L
#undef C
#include "stb_vorbis.c"

#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>

namespace sakura {

// ============================================================================
// 1. Ogg Vorbis Compressed Audio Decoder & Chunked Streamer (stb_vorbis)
// ============================================================================
struct OggVorbisStream::Impl {
    std::vector<std::uint8_t> backingBytes;
    stb_vorbis* vorbis{nullptr};
    std::uint32_t sampleRate{0};
    std::uint32_t channels{0};
    std::uint64_t decodedFrames{0};

    ~Impl() { close(); }

    void close() {
        if (vorbis != nullptr) {
            stb_vorbis_close(vorbis);
            vorbis = nullptr;
        }
        sampleRate = 0u;
        channels = 0u;
    }
};

OggVorbisStream::OggVorbisStream() : impl_(std::make_unique<Impl>()) {}
OggVorbisStream::~OggVorbisStream() = default;

bool OggVorbisStream::openMemory(std::vector<std::uint8_t> encodedOggBytes) {
    impl_->close();
    if (encodedOggBytes.empty()) return false;
    impl_->backingBytes = std::move(encodedOggBytes);
    int err = 0;
    impl_->vorbis = stb_vorbis_open_memory(
        impl_->backingBytes.data(),
        static_cast<int>(impl_->backingBytes.size()),
        &err, nullptr);
    if (impl_->vorbis == nullptr) return false;
    const stb_vorbis_info info = stb_vorbis_get_info(impl_->vorbis);
    impl_->sampleRate = static_cast<std::uint32_t>(info.sample_rate);
    impl_->channels   = static_cast<std::uint32_t>(info.channels);
    impl_->decodedFrames = 0u;
    return impl_->sampleRate > 0u && impl_->channels > 0u;
}

bool OggVorbisStream::openFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const auto sz = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> buf(sz);
    if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(sz))) return false;
    return openMemory(std::move(buf));
}

void OggVorbisStream::close() { impl_->close(); }

void OggVorbisStream::rewind() {
    if (impl_->vorbis != nullptr) stb_vorbis_seek_start(impl_->vorbis);
}

std::size_t OggVorbisStream::decodeChunkFrames(float* outInterleaved, std::size_t maxFrames, bool loop) {
    if (impl_->vorbis == nullptr || outInterleaved == nullptr || maxFrames == 0u || impl_->channels == 0u) {
        return 0u;
    }
    const int reqFloats = static_cast<int>(maxFrames * impl_->channels);
    int gotFrames = stb_vorbis_get_samples_float_interleaved(
        impl_->vorbis, static_cast<int>(impl_->channels), outInterleaved, reqFloats);
    if (gotFrames == 0 && loop) {
        stb_vorbis_seek_start(impl_->vorbis);
        gotFrames = stb_vorbis_get_samples_float_interleaved(
            impl_->vorbis, static_cast<int>(impl_->channels), outInterleaved, reqFloats);
    }
    if (gotFrames < 0) gotFrames = 0;
    impl_->decodedFrames += static_cast<std::uint64_t>(gotFrames);
    return static_cast<std::size_t>(gotFrames);
}

bool OggVorbisStream::isOpen() const noexcept { return impl_->vorbis != nullptr; }
std::uint32_t OggVorbisStream::sampleRate() const noexcept { return impl_->sampleRate; }
std::uint32_t OggVorbisStream::channels() const noexcept { return impl_->channels; }
std::uint64_t OggVorbisStream::totalDecodedFrames() const noexcept { return impl_->decodedFrames; }

bool AudioEngine::loadOggVorbisFromMemory(const std::uint8_t* bytes, std::size_t size, SoundResource& outSound) {
    if (bytes == nullptr || size < 16u) return false;
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_memory(bytes, static_cast<int>(size), &err, nullptr);
    if (v == nullptr) return false;

    const stb_vorbis_info info = stb_vorbis_get_info(v);
    const unsigned int totalFrames = stb_vorbis_stream_length_in_samples(v);
    if (info.channels <= 0 || info.sample_rate <= 0 || totalFrames == 0u) {
        stb_vorbis_close(v);
        return false;
    }

    outSound.channels = static_cast<std::uint32_t>(info.channels);
    outSound.sampleRate = static_cast<std::uint32_t>(info.sample_rate);
    outSound.samples.resize(static_cast<std::size_t>(totalFrames) * outSound.channels);
    const int decoded = stb_vorbis_get_samples_float_interleaved(
        v, info.channels, outSound.samples.data(), static_cast<int>(outSound.samples.size()));
    stb_vorbis_close(v);
    if (decoded <= 0) {
        outSound.samples.clear();
        return false;
    }
    outSound.samples.resize(static_cast<std::size_t>(decoded) * outSound.channels);
    return true;
}

bool AudioEngine::loadOggVorbisFile(const std::string& path, SoundResource& outSound) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const auto sz = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> buf(sz);
    if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(sz))) return false;
    outSound.sourcePath = path;
    return loadOggVorbisFromMemory(buf.data(), buf.size(), outSound);
}

// ============================================================================
// 2. Native OS Hardware Playback Device via miniaudio (with Null CI fallback)
// ============================================================================
struct AudioEngine::HardwareDeviceState {
    ma_context context{};
    ma_device device{};
    bool contextInit{false};
    bool deviceStarted{false};
    std::string backendLabel{"Stopped"};

    static constexpr std::size_t kRingFrames = 16384u; // ~370ms stereo ringbuffer
    std::array<float, kRingFrames * 2u> stereoRing{};
    std::atomic<std::size_t> writeCursor{0u};
    std::atomic<std::size_t> readCursor{0u};
    std::atomic<std::uint64_t> callbackFrames{0u};

    static void dataCallback(ma_device* pDevice, void* pOutput, const void* /*pInput*/, ma_uint32 frameCount) {
        auto* self = static_cast<HardwareDeviceState*>(pDevice->pUserData);
        auto* out = static_cast<float*>(pOutput);
        if (self == nullptr || out == nullptr) return;

        std::size_t r = self->readCursor.load(std::memory_order_relaxed);
        const std::size_t w = self->writeCursor.load(std::memory_order_acquire);
        for (ma_uint32 f = 0u; f < frameCount; ++f) {
            if (r != w) {
                const std::size_t idx = (r % kRingFrames) * 2u;
                out[f * 2u + 0u] = self->stereoRing[idx + 0u];
                out[f * 2u + 1u] = self->stereoRing[idx + 1u];
                ++r;
            } else {
                out[f * 2u + 0u] = 0.0f;
                out[f * 2u + 1u] = 0.0f;
            }
        }
        self->readCursor.store(r, std::memory_order_release);
        self->callbackFrames.fetch_add(frameCount, std::memory_order_relaxed);
    }

    void shutdown() {
        if (deviceStarted) {
            ma_device_uninit(&device);
            deviceStarted = false;
        }
        if (contextInit) {
            ma_context_uninit(&context);
            contextInit = false;
        }
        backendLabel = "Stopped";
    }

    ~HardwareDeviceState() { shutdown(); }
};

AudioEngine::AudioEngine() {
    reverbCombDelayL_.assign(2205u, 0.0f);
    reverbCombDelayR_.assign(2417u, 0.0f);
    recentMixedMono_.assign(256u, 0.0f);
}

AudioEngine::~AudioEngine() {
    stopHardwareDevice();
}

bool AudioEngine::startHardwareDevice(std::uint32_t sampleRate, bool allowHeadlessNullFallback) {
    stopHardwareDevice();
    hwDevice_ = std::make_unique<HardwareDeviceState>();

    ma_context_config ctxCfg = ma_context_config_init();
    ma_result res = ma_context_init(nullptr, 0, &ctxCfg, &hwDevice_->context);
    if (res != MA_SUCCESS && allowHeadlessNullFallback) {
        const ma_backend nullBackend = ma_backend_null;
        res = ma_context_init(&nullBackend, 1, &ctxCfg, &hwDevice_->context);
    }
    if (res != MA_SUCCESS) {
        hwDevice_.reset();
        return false;
    }
    hwDevice_->contextInit = true;

    ma_device_config devCfg = ma_device_config_init(ma_device_type_playback);
    devCfg.playback.format   = ma_format_f32;
    devCfg.playback.channels = 2u;
    devCfg.sampleRate        = sampleRate;
    devCfg.dataCallback      = HardwareDeviceState::dataCallback;
    devCfg.pUserData         = hwDevice_.get();

    res = ma_device_init(&hwDevice_->context, &devCfg, &hwDevice_->device);
    if (res != MA_SUCCESS && allowHeadlessNullFallback && hwDevice_->context.backend != ma_backend_null) {
        ma_context_uninit(&hwDevice_->context);
        hwDevice_->contextInit = false;
        const ma_backend nullBackend = ma_backend_null;
        if (ma_context_init(&nullBackend, 1, &ctxCfg, &hwDevice_->context) == MA_SUCCESS) {
            hwDevice_->contextInit = true;
            res = ma_device_init(&hwDevice_->context, &devCfg, &hwDevice_->device);
        }
    }
    if (res != MA_SUCCESS) {
        hwDevice_->shutdown();
        hwDevice_.reset();
        return false;
    }

    if (ma_device_start(&hwDevice_->device) != MA_SUCCESS) {
        ma_device_uninit(&hwDevice_->device);
        hwDevice_->shutdown();
        hwDevice_.reset();
        return false;
    }

    hwDevice_->deviceStarted = true;
    hwDevice_->backendLabel = ma_get_backend_name(hwDevice_->context.backend);
    return true;
}

void AudioEngine::stopHardwareDevice() {
    if (hwDevice_) {
        hwDevice_->shutdown();
        hwDevice_.reset();
    }
}

bool AudioEngine::isHardwareDeviceActive() const noexcept {
    return hwDevice_ != nullptr && hwDevice_->deviceStarted;
}

std::string AudioEngine::hardwareBackendName() const {
    return (hwDevice_ != nullptr) ? hwDevice_->backendLabel : std::string("Stopped");
}

std::uint64_t AudioEngine::hardwareCallbackFramesConsumed() const noexcept {
    return (hwDevice_ != nullptr) ? hwDevice_->callbackFrames.load(std::memory_order_relaxed) : 0u;
}

void AudioEngine::pushStereoToHardwareRing(const float* interleavedStereo, std::size_t frames) {
    if (!isHardwareDeviceActive() || interleavedStereo == nullptr || frames == 0u) return;
    std::size_t w = hwDevice_->writeCursor.load(std::memory_order_relaxed);
    const std::size_t r = hwDevice_->readCursor.load(std::memory_order_acquire);
    for (std::size_t f = 0u; f < frames; ++f) {
        if (w - r >= HardwareDeviceState::kRingFrames) break;
        const std::size_t idx = (w % HardwareDeviceState::kRingFrames) * 2u;
        hwDevice_->stereoRing[idx + 0u] = interleavedStereo[f * 2u + 0u];
        hwDevice_->stereoRing[idx + 1u] = interleavedStereo[f * 2u + 1u];
        ++w;
    }
    hwDevice_->writeCursor.store(w, std::memory_order_release);
}

} // namespace sakura
