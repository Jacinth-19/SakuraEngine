#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Math.hpp"

namespace sakura {

// Port of Wicked Engine's wi::audio::SUBMIX_TYPE & REVERB_PRESET
enum class AudioSubmixType : std::uint32_t {
    SoundEffect = 0,
    Music,
    Voice,
    User0,
    Count,
};

enum class AudioReverbPreset : std::uint32_t {
    Default = 0,
    Generic,
    Forest,
    Cathedral,
    ShrineCourtyard,
};

// Decoded PCM buffer (supports mono/stereo WAV import/export & procedural synthesis)
struct SoundResource {
    std::string name;
    std::string sourcePath;
    std::uint32_t sampleRate = 44100u;
    std::uint32_t channels = 1u;
    std::vector<float> samples; // interleaved [-1..1]

    bool isValid() const noexcept { return !samples.empty() && sampleRate > 0u && channels > 0u; }
    float durationSeconds() const noexcept {
        if (!isValid()) return 0.0f;
        return static_cast<float>(samples.size() / channels) / static_cast<float>(sampleRate);
    }
};

// Port of Wicked Engine's wi::audio::SoundInstance3D
struct SoundInstance3D {
    Vec3 listenerPos{0.0f, 1.65f, 3.8f};
    Vec3 listenerUp{0.0f, 1.0f, 0.0f};
    Vec3 listenerFront{0.0f, 0.0f, -1.0f};
    Vec3 listenerVelocity{0.0f, 0.0f, 0.0f};
    Vec3 emitterPos{0.0f, 1.65f, 0.0f};
    Vec3 emitterVelocity{0.0f, 0.0f, 0.0f};
    float emitterRadius = 0.6f;
    float maxDistance = 18.0f;
};

// Port of Wicked Engine's wi::audio::SoundInstance & wi::scene::SoundComponent
struct SoundInstance {
    int soundId = -1;
    AudioSubmixType submix = AudioSubmixType::SoundEffect;
    bool playing = false;
    bool looped = false;
    bool enableReverb = true;
    bool spatial3D = true;
    float volume = 1.0f;
    float pitch = 1.0f;
    double cursorFrames = 0.0;

    // Computed 3D spatialization gains
    float computedLeftGain = 1.0f;
    float computedRightGain = 1.0f;
    float computedDopplerPitch = 1.0f;
    SoundInstance3D spatial{};
};

// Feature #7: Real-time 512-pt Radix-2 FFT + 20-Band Mel Filterbank + 13-Coeff MFCC + F1/F2 Formant Classifier
struct VoiceLipSyncFrame {
    float rmsEnvelope = 0.0f;
    float estimatedF1Hz = 0.0f;
    float estimatedF2Hz = 0.0f;
    float weightAa = 0.0f;
    float weightIh = 0.0f;
    float weightUu = 0.0f;
    float weightEe = 0.0f;
    float weightOh = 0.0f;
    const char* dominantPhoneme = "Sil";
    std::array<float, 13> mfcc{};
    std::array<float, 32> spectrumBins{};
};

class AudioEngine {
public:
    AudioEngine();

    // RIFF/WAVE (.wav) Importer & Exporter (8/16/24/32-bit PCM & 32-bit IEEE float)
    static bool loadWavFromMemory(const std::uint8_t* bytes, std::size_t size, SoundResource& outSound);
    static bool loadWavFile(const std::string& path, SoundResource& outSound);
    static bool saveWavFile(const std::string& path, const SoundResource& sound);

    // Built-in procedural anime sound assets (Japanese voice line, Katana spirit slash, Koto shrine chime)
    static SoundResource synthesizeAnimeVoiceLine(); // Formant-synthesized "Sa-ku-ra En-jin Ki-dou!"
    static SoundResource synthesizeKatanaSlashSfx();
    static SoundResource synthesizeShrineKotoLoop();

    int registerSound(SoundResource sound);
    const SoundResource* getSound(int soundId) const noexcept;
    const std::vector<SoundResource>& sounds() const noexcept { return sounds_; }

    int createInstance(int soundId, AudioSubmixType submix, bool looped = false, bool spatial3D = false);
    SoundInstance* getInstance(int instanceId) noexcept;
    const std::vector<SoundInstance>& instances() const noexcept { return instances_; }

    void play(int instanceId);
    void pause(int instanceId);
    void stop(int instanceId);
    void update3D(int instanceId, const SoundInstance3D& params3D);

    void setMasterVolume(float vol) noexcept { masterVolume_ = saturate(vol); }
    float masterVolume() const noexcept { return masterVolume_; }
    void setSubmixVolume(AudioSubmixType type, float vol) noexcept;
    float getSubmixVolume(AudioSubmixType type) const noexcept;
    void setReverbPreset(AudioReverbPreset preset) noexcept { reverbPreset_ = preset; }
    AudioReverbPreset reverbPreset() const noexcept { return reverbPreset_; }

    // Mixes dt seconds of stereo audio, applies 3D panning + Schroeder reverb, and computes FFT Lip-Sync!
    void mixFrame(float dt, anime::ExpressionComponent* driveExpressions = nullptr);
    void analyzeFormantLipSync(const std::vector<float>& voiceMono, std::uint32_t sampleRate);

    const VoiceLipSyncFrame& latestLipSync() const noexcept { return lipSync_; }
    const std::vector<float>& recentMixedWaveform() const noexcept { return recentMixedMono_; }

private:

    std::vector<SoundResource> sounds_;
    std::vector<SoundInstance> instances_;
    std::array<float, static_cast<std::size_t>(AudioSubmixType::Count)> submixVolumes_{{1.0f, 0.80f, 1.0f, 1.0f}};
    float masterVolume_ = 0.92f;
    AudioReverbPreset reverbPreset_ = AudioReverbPreset::ShrineCourtyard;

    std::vector<float> reverbCombDelayL_;
    std::vector<float> reverbCombDelayR_;
    std::size_t reverbCursor_ = 0u;

    std::vector<float> recentMixedMono_;
    VoiceLipSyncFrame lipSync_{};
};

} // namespace sakura
