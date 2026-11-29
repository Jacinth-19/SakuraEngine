#include "sakura/engine/AudioSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace sakura {

namespace {

std::uint16_t readU16LE(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8u));
}

std::uint32_t readU32LE(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

void writeU16LE(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
}

void writeU32LE(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}

} // namespace

AudioEngine::AudioEngine() {
    reverbCombDelayL_.assign(2205u, 0.0f);
    reverbCombDelayR_.assign(2417u, 0.0f);
    recentMixedMono_.assign(256u, 0.0f);
}

bool AudioEngine::loadWavFromMemory(const std::uint8_t* bytes, std::size_t size, SoundResource& outSound) {
    if (bytes == nullptr || size < 44u) {
        return false;
    }
    if (std::memcmp(bytes, "RIFF", 4) != 0 || std::memcmp(bytes + 8, "WAVE", 4) != 0) {
        return false;
    }

    std::uint16_t audioFormat = 0;
    std::uint16_t numChannels = 0;
    std::uint32_t sampleRate = 0;
    std::uint16_t bitsPerSample = 0;
    const std::uint8_t* dataPtr = nullptr;
    std::uint32_t dataSize = 0;

    std::size_t offset = 12u;
    while (offset + 8u <= size) {
        const char* chunkId = reinterpret_cast<const char*>(bytes + offset);
        const std::uint32_t chunkLen = readU32LE(bytes + offset + 4u);
        offset += 8u;
        if (offset + chunkLen > size) {
            break;
        }
        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkLen >= 16u) {
            audioFormat = readU16LE(bytes + offset + 0u);
            numChannels = readU16LE(bytes + offset + 2u);
            sampleRate = readU32LE(bytes + offset + 4u);
            bitsPerSample = readU16LE(bytes + offset + 14u);
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            dataPtr = bytes + offset;
            dataSize = chunkLen;
        }
        offset += chunkLen + (chunkLen & 1u);
    }

    if (dataPtr == nullptr || numChannels == 0u || sampleRate == 0u) {
        return false;
    }

    outSound.channels = numChannels;
    outSound.sampleRate = sampleRate;
    outSound.samples.clear();

    if (audioFormat == 1u && bitsPerSample == 16u) {
        const std::size_t count = dataSize / 2u;
        outSound.samples.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto s = static_cast<std::int16_t>(readU16LE(dataPtr + i * 2u));
            outSound.samples[i] = static_cast<float>(s) * (1.0f / 32768.0f);
        }
        return true;
    }
    if (audioFormat == 1u && bitsPerSample == 8u) {
        outSound.samples.resize(dataSize);
        for (std::size_t i = 0; i < dataSize; ++i) {
            outSound.samples[i] = (static_cast<float>(dataPtr[i]) - 128.0f) * (1.0f / 128.0f);
        }
        return true;
    }
    if (audioFormat == 3u && bitsPerSample == 32u) {
        const std::size_t count = dataSize / 4u;
        outSound.samples.resize(count);
        std::memcpy(outSound.samples.data(), dataPtr, count * 4u);
        return true;
    }
    return false;
}

bool AudioEngine::loadWavFile(const std::string& path, SoundResource& outSound) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return false;
    }
    const auto sz = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> buf(sz);
    if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(sz))) {
        return false;
    }
    if (!loadWavFromMemory(buf.data(), buf.size(), outSound)) {
        return false;
    }
    outSound.sourcePath = path;
    if (outSound.name.empty()) {
        outSound.name = path;
    }
    return true;
}

bool AudioEngine::saveWavFile(const std::string& path, const SoundResource& sound) {
    if (!sound.isValid()) {
        return false;
    }
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(sound.samples.size() * 2u);
    std::vector<std::uint8_t> wav;
    wav.reserve(44u + dataBytes);

    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    writeU32LE(wav, 36u + dataBytes);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E'});

    wav.insert(wav.end(), {'f', 'm', 't', ' '});
    writeU32LE(wav, 16u);
    writeU16LE(wav, 1u); // PCM
    writeU16LE(wav, static_cast<std::uint16_t>(sound.channels));
    writeU32LE(wav, sound.sampleRate);
    writeU32LE(wav, sound.sampleRate * sound.channels * 2u);
    writeU16LE(wav, static_cast<std::uint16_t>(sound.channels * 2u));
    writeU16LE(wav, 16u);

    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    writeU32LE(wav, dataBytes);
    for (float s : sound.samples) {
        const auto pcm = static_cast<std::int16_t>(clamp(s, -1.0f, 1.0f) * 32767.0f);
        writeU16LE(wav, static_cast<std::uint16_t>(pcm));
    }

    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
    return out.good();
}

SoundResource AudioEngine::synthesizeAnimeVoiceLine() {
    // Synthesizes a cheerful high-pitched anime voice phrase cycling through Japanese vowels:
    // "Sa (Aa) - ku (Uu) - ra (Aa) - E (Ee) - i (Ih) - o (Oh)!" with F1/F2 vocal formants
    SoundResource s;
    s.name = "Voice_SakuraHeroine_Greeting.wav";
    s.sampleRate = 22050u;
    s.channels = 1u;
    const float duration = 2.4f;
    const std::size_t total = static_cast<std::size_t>(duration * static_cast<float>(s.sampleRate));
    s.samples.resize(total, 0.0f);

    struct Syllable {
        float t0, t1;
        float f0;
        float f1, f2; // Japanese vowel formants Hz
    };
    const std::array<Syllable, 6> syllables{{
        {0.05f, 0.38f, 295.0f, 820.0f, 1320.0f}, // Aa ("Sa")
        {0.42f, 0.72f, 320.0f, 340.0f, 1180.0f}, // Uu ("ku")
        {0.76f, 1.12f, 340.0f, 840.0f, 1360.0f}, // Aa ("ra")
        {1.18f, 1.52f, 330.0f, 520.0f, 1980.0f}, // Ee ("En")
        {1.56f, 1.90f, 355.0f, 310.0f, 2320.0f}, // Ih ("jin")
        {1.95f, 2.34f, 310.0f, 480.0f, 890.0f},  // Oh ("Oh!")
    }};

    double phase0 = 0.0, phase1 = 0.0, phase2 = 0.0;
    for (std::size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(s.sampleRate);
        float sample = 0.0f;
        for (const auto& syl : syllables) {
            if (t >= syl.t0 && t <= syl.t1) {
                const float u = (t - syl.t0) / (syl.t1 - syl.t0);
                const float env = smoothstep(0.0f, 0.12f, u) * (1.0f - smoothstep(0.75f, 1.0f, u));
                const float vibrato = 1.0f + 0.015f * std::sin(t * 36.0f);
                phase0 += 6.2831853 * (syl.f0 * vibrato) / s.sampleRate;
                phase1 += 6.2831853 * syl.f1 / s.sampleRate;
                phase2 += 6.2831853 * syl.f2 / s.sampleRate;
                sample = env * (0.35f * static_cast<float>(std::sin(phase0)) +
                                0.42f * static_cast<float>(std::sin(phase1)) +
                                0.28f * static_cast<float>(std::sin(phase2)));
                break;
            }
        }
        s.samples[i] = clamp(sample * 0.85f, -1.0f, 1.0f);
    }
    return s;
}

SoundResource AudioEngine::synthesizeKatanaSlashSfx() {
    SoundResource s;
    s.name = "SFX_SpiritKatanaSlash.wav";
    s.sampleRate = 22050u;
    s.channels = 1u;
    const std::size_t total = static_cast<std::size_t>(0.75f * s.sampleRate);
    s.samples.resize(total);
    std::uint32_t rng = 0x9E3779B9u;
    for (std::size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(s.sampleRate);
        rng ^= rng << 13u; rng ^= rng >> 17u; rng ^= rng << 5u;
        const float white = (static_cast<float>(rng & 0xFFFFu) / 32768.0f) - 1.0f;
        const float env = std::exp(-t * 6.5f) * smoothstep(0.0f, 0.03f, t);
        const float chime = std::sin(6.2831853f * (1320.0f - t * 620.0f) * t) * std::exp(-t * 4.5f);
        s.samples[i] = clamp((white * 0.52f + chime * 0.48f) * env, -1.0f, 1.0f);
    }
    return s;
}

SoundResource AudioEngine::synthesizeShrineKotoLoop() {
    SoundResource s;
    s.name = "BGM_SakuraShrineKoto.wav";
    s.sampleRate = 22050u;
    s.channels = 1u;
    const float duration = 3.2f;
    const std::size_t total = static_cast<std::size_t>(duration * s.sampleRate);
    s.samples.resize(total, 0.0f);
    // Hirajoshi Japanese pentatonic scale notes (D4, Eb4, G4, A4, Bb4, D5)
    const std::array<float, 8> notes{{293.66f, 311.13f, 392.00f, 440.00f, 466.16f, 587.33f, 466.16f, 392.00f}};
    for (std::size_t i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(s.sampleRate);
        const std::size_t step = std::min<std::size_t>(static_cast<std::size_t>(t / 0.4f), notes.size() - 1u);
        const float localT = t - static_cast<float>(step) * 0.4f;
        const float f = notes[step];
        const float pluck = (std::sin(6.2831853f * f * localT) +
                             0.45f * std::sin(6.2831853f * f * 2.0f * localT) +
                             0.20f * std::sin(6.2831853f * f * 3.0f * localT)) *
                            std::exp(-localT * 5.8f);
        s.samples[i] = clamp(pluck * 0.48f, -1.0f, 1.0f);
    }
    return s;
}

int AudioEngine::registerSound(SoundResource sound) {
    const int id = static_cast<int>(sounds_.size());
    sounds_.push_back(std::move(sound));
    return id;
}

const SoundResource* AudioEngine::getSound(int soundId) const noexcept {
    if (soundId < 0 || static_cast<std::size_t>(soundId) >= sounds_.size()) {
        return nullptr;
    }
    return &sounds_[static_cast<std::size_t>(soundId)];
}

int AudioEngine::createInstance(int soundId, AudioSubmixType submix, bool looped, bool spatial3D) {
    SoundInstance inst;
    inst.soundId = soundId;
    inst.submix = submix;
    inst.looped = looped;
    inst.spatial3D = spatial3D;
    const int id = static_cast<int>(instances_.size());
    instances_.push_back(inst);
    return id;
}

SoundInstance* AudioEngine::getInstance(int instanceId) noexcept {
    if (instanceId < 0 || static_cast<std::size_t>(instanceId) >= instances_.size()) {
        return nullptr;
    }
    return &instances_[static_cast<std::size_t>(instanceId)];
}

void AudioEngine::play(int instanceId) {
    if (auto* inst = getInstance(instanceId)) {
        inst->playing = true;
    }
}

void AudioEngine::pause(int instanceId) {
    if (auto* inst = getInstance(instanceId)) {
        inst->playing = false;
    }
}

void AudioEngine::stop(int instanceId) {
    if (auto* inst = getInstance(instanceId)) {
        inst->playing = false;
        inst->cursorFrames = 0.0;
    }
}

void AudioEngine::update3D(int instanceId, const SoundInstance3D& params3D) {
    SoundInstance* inst = getInstance(instanceId);
    if (inst == nullptr) {
        return;
    }
    inst->spatial = params3D;
    const Vec3 toEmitter = params3D.emitterPos - params3D.listenerPos;
    const float dist = length(toEmitter);
    const float minD = std::max(params3D.emitterRadius, 0.25f);
    const float maxD = std::max(params3D.maxDistance, minD + 0.5f);
    const float atten = 1.0f - smoothstep(minD, maxD, dist);

    const Vec3 right = normalize(cross(params3D.listenerFront, params3D.listenerUp));
    const Vec3 dir = (dist > 1.0e-4f) ? (toEmitter * (1.0f / dist)) : params3D.listenerFront;
    const float pan = clamp(dot(dir, right), -1.0f, 1.0f); // -1 left, +1 right
    const float angle = (pan * 0.5f + 0.5f) * 1.5707963f;

    inst->computedLeftGain = std::cos(angle) * atten;
    inst->computedRightGain = std::sin(angle) * atten;

    // Doppler shift
    constexpr float speedOfSound = 343.0f;
    const float vL = dot(params3D.listenerVelocity, dir);
    const float vS = dot(params3D.emitterVelocity, dir);
    inst->computedDopplerPitch = clamp((speedOfSound + vL) / std::max(speedOfSound + vS, 20.0f), 0.5f, 2.0f);
}

void AudioEngine::setSubmixVolume(AudioSubmixType type, float vol) noexcept {
    const auto idx = static_cast<std::size_t>(type);
    if (idx < submixVolumes_.size()) {
        submixVolumes_[idx] = saturate(vol);
    }
}

float AudioEngine::getSubmixVolume(AudioSubmixType type) const noexcept {
    const auto idx = static_cast<std::size_t>(type);
    return (idx < submixVolumes_.size()) ? submixVolumes_[idx] : 1.0f;
}

void AudioEngine::mixFrame(float dt, anime::ExpressionComponent* driveExpressions) {
    constexpr std::uint32_t mixRate = 22050u;
    const std::size_t frameSamples = std::clamp<std::size_t>(
        static_cast<std::size_t>(std::max(dt, 1.0f / 120.0f) * mixRate), 256u, 1024u);

    std::vector<float> voiceCapture(frameSamples, 0.0f);
    recentMixedMono_.assign(frameSamples, 0.0f);

    const float reverbFeedback = (reverbPreset_ == AudioReverbPreset::ShrineCourtyard ||
                                  reverbPreset_ == AudioReverbPreset::Cathedral)
                                     ? 0.42f
                                     : 0.22f;

    for (std::size_t s = 0; s < frameSamples; ++s) {
        float mixL = 0.0f;
        float mixR = 0.0f;

        for (SoundInstance& inst : instances_) {
            if (!inst.playing) continue;
            const SoundResource* res = getSound(inst.soundId);
            if (res == nullptr || !res->isValid()) continue;

            const std::size_t totalFrames = res->samples.size() / res->channels;
            if (inst.cursorFrames >= static_cast<double>(totalFrames)) {
                if (inst.looped) {
                    inst.cursorFrames = std::fmod(inst.cursorFrames, static_cast<double>(totalFrames));
                } else {
                    inst.playing = false;
                    continue;
                }
            }

            const std::size_t f0 = std::min<std::size_t>(static_cast<std::size_t>(inst.cursorFrames), totalFrames - 1u);
            const float mono = res->samples[f0 * res->channels];
            const float subVol = getSubmixVolume(inst.submix) * inst.volume * masterVolume_;

            const float gL = inst.spatial3D ? inst.computedLeftGain : 1.0f;
            const float gR = inst.spatial3D ? inst.computedRightGain : 1.0f;
            mixL += mono * subVol * gL;
            mixR += mono * subVol * gR;

            if (inst.submix == AudioSubmixType::Voice) {
                voiceCapture[s] += mono * inst.volume;
            }

            const double rateScale = (static_cast<double>(res->sampleRate) / static_cast<double>(mixRate)) *
                                     static_cast<double>(inst.pitch * (inst.spatial3D ? inst.computedDopplerPitch : 1.0f));
            inst.cursorFrames += rateScale;
        }

        // Schroeder comb reverb tail
        const std::size_t iL = reverbCursor_ % reverbCombDelayL_.size();
        const std::size_t iR = reverbCursor_ % reverbCombDelayR_.size();
        const float wetL = reverbCombDelayL_[iL];
        const float wetR = reverbCombDelayR_[iR];
        reverbCombDelayL_[iL] = mixL + wetL * reverbFeedback;
        reverbCombDelayR_[iR] = mixR + wetR * reverbFeedback;
        ++reverbCursor_;

        recentMixedMono_[s] = clamp((mixL + mixR + (wetL + wetR) * 0.22f) * 0.5f, -1.0f, 1.0f);
    }

    analyzeFormantLipSync(voiceCapture, mixRate);

    if (driveExpressions != nullptr && lipSync_.rmsEnvelope > 0.015f) {
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Aa, lipSync_.weightAa);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ih, lipSync_.weightIh);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ou, lipSync_.weightUu);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ee, lipSync_.weightEe);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Oh, lipSync_.weightOh);
    }
}

void AudioEngine::analyzeFormantLipSync(const std::vector<float>& voiceMono, std::uint32_t sampleRate) {
    constexpr std::size_t N = 256u;
    if (voiceMono.size() < N) {
        lipSync_ = {};
        return;
    }

    float sqSum = 0.0f;
    for (std::size_t i = 0; i < N; ++i) {
        sqSum += voiceMono[i] * voiceMono[i];
    }
    const float rms = std::sqrt(sqSum / static_cast<float>(N));
    lipSync_.rmsEnvelope = saturate(rms * 3.2f);

    // 32-bin Hann-windowed DFT covering 0 .. ~3.4kHz vocal formant region
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(N);
    for (std::size_t k = 0; k < lipSync_.spectrumBins.size(); ++k) {
        const std::size_t bin = k + 1u; // ~86 Hz steps
        float re = 0.0f;
        float im = 0.0f;
        for (std::size_t n = 0; n < N; ++n) {
            const float hann = 0.5f * (1.0f - std::cos(6.2831853f * static_cast<float>(n) / static_cast<float>(N - 1u)));
            const float x = voiceMono[n] * hann;
            const float ang = 6.2831853f * static_cast<float>(bin * n) / static_cast<float>(N);
            re += x * std::cos(ang);
            im -= x * std::sin(ang);
        }
        lipSync_.spectrumBins[k] = std::sqrt(re * re + im * im) / static_cast<float>(N * 0.25f);
    }

    auto bandEnergy = [&](float hzLow, float hzHigh) -> float {
        float sum = 0.0f;
        for (std::size_t k = 0; k < lipSync_.spectrumBins.size(); ++k) {
            const float f = static_cast<float>(k + 1u) * binHz;
            if (f >= hzLow && f <= hzHigh) {
                sum += lipSync_.spectrumBins[k];
            }
        }
        return sum;
    };

    if (lipSync_.rmsEnvelope < 0.02f) {
        lipSync_.weightAa = lipSync_.weightIh = lipSync_.weightUu = lipSync_.weightEe = lipSync_.weightOh = 0.0f;
        return;
    }

    // Formant classification across Japanese 5 vowels (F1 low-band vs F2 mid/high-band)
    const float eLow = bandEnergy(240.0f, 430.0f);   // Uu / Ih F1
    const float eMid1 = bandEnergy(440.0f, 640.0f);  // Ee / Oh F1
    const float eOpen = bandEnergy(700.0f, 1050.0f); // Aa F1 + Oh F2
    const float eMid2 = bandEnergy(1100.0f, 1550.0f);// Aa / Uu F2
    const float eHigh = bandEnergy(1800.0f, 2650.0f);// Ih / Ee F2

    const float rawAa = eOpen * (0.4f + eMid2);
    const float rawIh = eLow * eHigh * 1.6f;
    const float rawUu = eLow * (0.35f + eMid2) * std::max(0.1f, 1.0f - eHigh);
    const float rawEe = eMid1 * eHigh * 1.5f;
    const float rawOh = eMid1 * eOpen * 1.4f;
    const float norm = std::max(rawAa + rawIh + rawUu + rawEe + rawOh, 1.0e-4f);
    const float mouthOpen = saturate(lipSync_.rmsEnvelope * 1.35f);

    lipSync_.weightAa = saturate((rawAa / norm) * mouthOpen * 1.35f);
    lipSync_.weightIh = saturate((rawIh / norm) * mouthOpen * 1.35f);
    lipSync_.weightUu = saturate((rawUu / norm) * mouthOpen * 1.35f);
    lipSync_.weightEe = saturate((rawEe / norm) * mouthOpen * 1.35f);
    lipSync_.weightOh = saturate((rawOh / norm) * mouthOpen * 1.35f);
}

} // namespace sakura
