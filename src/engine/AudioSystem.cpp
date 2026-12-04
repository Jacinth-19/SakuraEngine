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
    std::vector<float> stereoOut(frameSamples * 2u, 0.0f);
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

        const float outL = clamp(mixL + wetL * 0.22f, -1.0f, 1.0f);
        const float outR = clamp(mixR + wetR * 0.22f, -1.0f, 1.0f);
        stereoOut[s * 2u + 0u] = outL;
        stereoOut[s * 2u + 1u] = outR;
        recentMixedMono_[s] = (outL + outR) * 0.5f;
    }

    pushStereoToHardwareRing(stereoOut.data(), frameSamples);

    analyzeFormantLipSync(voiceCapture, mixRate);

    if (driveExpressions != nullptr) {
        driveExpressions->forceTalking = false; // Driven by real FFT/MFCC classifier instead of random cycling!
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Aa, lipSync_.weightAa);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ih, lipSync_.weightIh);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ou, lipSync_.weightUu);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Ee, lipSync_.weightEe);
        driveExpressions->setPresetWeight(anime::ExpressionPreset::Oh, lipSync_.weightOh);
    }
}

void AudioEngine::analyzeFormantLipSync(const std::vector<float>& voiceMono, std::uint32_t sampleRate) {
    // Feature #7: 512-point Radix-2 Cooley-Tukey FFT + 20-Band Mel Filterbank + 13-Coeff DCT-II MFCC + F1/F2 Classifier
    constexpr std::size_t N = 512u;
    if (voiceMono.empty() || sampleRate == 0u) {
        lipSync_ = {};
        return;
    }

    // Zero-pad or window up to N=512 samples with pre-emphasis (x'[n] = x[n] - 0.97*x[n-1]) + Hann window
    std::array<float, N> re{};
    std::array<float, N> im{};
    const std::size_t avail = std::min(voiceMono.size(), N);
    float sqSum = 0.0f;
    for (std::size_t n = 0; n < avail; ++n) {
        sqSum += voiceMono[n] * voiceMono[n];
        const float pre = voiceMono[n] - ((n > 0u) ? 0.95f * voiceMono[n - 1u] : 0.0f);
        const float hann = 0.5f * (1.0f - std::cos(6.2831853f * static_cast<float>(n) / static_cast<float>(N - 1u)));
        re[n] = pre * hann;
    }
    const float rms = std::sqrt(sqSum / static_cast<float>(std::max<std::size_t>(avail, 1u)));
    const float targetRms = saturate(rms * 3.4f);
    lipSync_.rmsEnvelope = lerp(lipSync_.rmsEnvelope, targetRms, 0.55f);

    // In-place Radix-2 Bit-Reversal Permutation + Butterfly FFT (N = 512 = 2^9)
    for (std::size_t i = 1u, j = 0u; i < N; ++i) {
        std::size_t bit = N >> 1u;
        for (; (j & bit) != 0u; bit >>= 1u) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (std::size_t len = 2u; len <= N; len <<= 1u) {
        const float ang = -6.2831853f / static_cast<float>(len);
        const float wlenRe = std::cos(ang);
        const float wlenIm = std::sin(ang);
        for (std::size_t i = 0u; i < N; i += len) {
            float wRe = 1.0f, wIm = 0.0f;
            const std::size_t half = len >> 1u;
            for (std::size_t j = 0u; j < half; ++j) {
                const float uRe = re[i + j], uIm = im[i + j];
                const float vRe = re[i + j + half] * wRe - im[i + j + half] * wIm;
                const float vIm = re[i + j + half] * wIm + im[i + j + half] * wRe;
                re[i + j] = uRe + vRe;
                im[i + j] = uIm + vIm;
                re[i + j + half] = uRe - vRe;
                im[i + j + half] = uIm - vIm;
                const float nextWRe = wRe * wlenRe - wIm * wlenIm;
                wIm = wRe * wlenIm + wIm * wlenRe;
                wRe = nextWRe;
            }
        }
    }

    constexpr std::size_t kHalf = N / 2u;
    std::array<float, kHalf> mag{};
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(N);
    for (std::size_t k = 0; k < kHalf; ++k) {
        mag[k] = std::sqrt(re[k] * re[k] + im[k] * im[k]) / static_cast<float>(N * 0.25f);
    }
    for (std::size_t b = 0; b < lipSync_.spectrumBins.size(); ++b) {
        const std::size_t k0 = b * 2u + 1u;
        lipSync_.spectrumBins[b] = (k0 + 1u < kHalf) ? 0.5f * (mag[k0] + mag[k0 + 1u]) : 0.0f;
    }

    // 20-Band Triangular Mel-Filterbank (150 Hz .. 4200 Hz) + DCT-II -> 13 MFCCs
    auto hzToMel = [](float hz) { return 2595.0f * std::log10(1.0f + hz / 700.0f); };
    auto melToHz = [](float mel) { return 700.0f * (std::pow(10.0f, mel / 2595.0f) - 1.0f); };
    constexpr int kMelBands = 20;
    const float melMin = hzToMel(150.0f);
    const float melMax = hzToMel(std::min(4200.0f, static_cast<float>(sampleRate) * 0.48f));
    std::array<float, kMelBands + 2> bandHz{};
    for (int m = 0; m < kMelBands + 2; ++m) {
        bandHz[static_cast<std::size_t>(m)] = melToHz(melMin + (melMax - melMin) * static_cast<float>(m) / static_cast<float>(kMelBands + 1));
    }

    std::array<float, kMelBands> logMel{};
    for (int m = 0; m < kMelBands; ++m) {
        const float fLeft = bandHz[static_cast<std::size_t>(m)];
        const float fCenter = bandHz[static_cast<std::size_t>(m + 1)];
        const float fRight = bandHz[static_cast<std::size_t>(m + 2)];
        float energy = 1.0e-7f;
        for (std::size_t k = 1u; k < kHalf; ++k) {
            const float f = static_cast<float>(k) * binHz;
            if (f >= fLeft && f <= fCenter) {
                energy += mag[k] * mag[k] * ((f - fLeft) / std::max(fCenter - fLeft, 1.0f));
            } else if (f > fCenter && f <= fRight) {
                energy += mag[k] * mag[k] * ((fRight - f) / std::max(fRight - fCenter, 1.0f));
            }
        }
        logMel[static_cast<std::size_t>(m)] = std::log(energy);
    }

    for (std::size_t c = 0; c < lipSync_.mfcc.size(); ++c) {
        float sum = 0.0f;
        for (int m = 0; m < kMelBands; ++m) {
            sum += logMel[static_cast<std::size_t>(m)] *
                   std::cos(3.14159265f * static_cast<float>(c) * (static_cast<float>(m) + 0.5f) / static_cast<float>(kMelBands));
        }
        lipSync_.mfcc[c] = sum * std::sqrt(2.0f / static_cast<float>(kMelBands));
    }

    if (lipSync_.rmsEnvelope < 0.02f) {
        lipSync_.weightAa *= 0.65f;
        lipSync_.weightIh *= 0.65f;
        lipSync_.weightUu *= 0.65f;
        lipSync_.weightEe *= 0.65f;
        lipSync_.weightOh *= 0.65f;
        lipSync_.dominantPhoneme = "Sil";
        return;
    }

    // Spectral-centroid-smoothed Peak Formant Finder for F1 (230..980 Hz) & F2 (980..2950 Hz)
    auto findFormantPeakHz = [&](float lowHz, float highHz) -> float {
        float weightedHz = 0.0f, totalW = 1.0e-6f;
        float peakVal = 0.0f, peakHz = 0.5f * (lowHz + highHz);
        for (std::size_t k = 1u; k + 1u < kHalf; ++k) {
            const float f = static_cast<float>(k) * binHz;
            if (f < lowHz || f > highHz) continue;
            const float smoothed = 0.25f * mag[k - 1u] + 0.50f * mag[k] + 0.25f * mag[k + 1u];
            const float w = smoothed * smoothed;
            weightedHz += f * w;
            totalW += w;
            if (smoothed > peakVal) { peakVal = smoothed; peakHz = f; }
        }
        return lerp(weightedHz / totalW, peakHz, 0.65f);
    };

    const float f1 = findFormantPeakHz(230.0f, 980.0f);
    const float f2 = findFormantPeakHz(980.0f, 2950.0f);
    lipSync_.estimatedF1Hz = f1;
    lipSync_.estimatedF2Hz = f2;

    // Calibrated Japanese 5-Vowel (F1, F2) + MFCC Spectral Tilt C1 Classifier:
    //   Aa: F1 ~ 780 Hz, F2 ~ 1240 Hz
    //   Ih: F1 ~ 310 Hz, F2 ~ 2320 Hz
    //   Uu: F1 ~ 340 Hz, F2 ~ 1050 Hz
    //   Ee: F1 ~ 490 Hz, F2 ~ 1960 Hz
    //   Oh: F1 ~ 510 Hz, F2 ~ 960 Hz
    auto vowelScore = [&](float protoF1, float protoF2, float c1Sign) -> float {
        const float d1 = (f1 - protoF1) / 185.0f;
        const float d2 = (f2 - protoF2) / 360.0f;
        const float mfccBoost = 1.0f + 0.12f * clamp(lipSync_.mfcc[1] * c1Sign * 0.1f, -0.5f, 0.8f);
        return std::exp(-0.5f * (d1 * d1 + d2 * d2)) * mfccBoost;
    };

    const std::array<float, 5> scores{{
        vowelScore(780.0f, 1240.0f,  1.0f), // Aa
        vowelScore(310.0f, 2320.0f, -1.0f), // Ih
        vowelScore(340.0f, 1050.0f,  0.5f), // Uu
        vowelScore(490.0f, 1960.0f, -0.7f), // Ee
        vowelScore(510.0f,  960.0f,  0.8f), // Oh
    }};
    float sumS = 1.0e-5f;
    std::size_t bestIdx = 0u;
    for (std::size_t i = 0; i < 5u; ++i) {
        sumS += scores[i];
        if (scores[i] > scores[bestIdx]) bestIdx = i;
    }
    static constexpr std::array<const char*, 5> kNames{{"Aa", "Ih", "Uu", "Ee", "Oh"}};
    lipSync_.dominantPhoneme = kNames[bestIdx];

    const float openGain = saturate(lipSync_.rmsEnvelope * 1.45f);
    // Coarticulation attack/release smoothing for organic anime mouth animation
    lipSync_.weightAa = lerp(lipSync_.weightAa, saturate((scores[0] / sumS) * openGain * 1.35f), 0.52f);
    lipSync_.weightIh = lerp(lipSync_.weightIh, saturate((scores[1] / sumS) * openGain * 1.35f), 0.52f);
    lipSync_.weightUu = lerp(lipSync_.weightUu, saturate((scores[2] / sumS) * openGain * 1.35f), 0.52f);
    lipSync_.weightEe = lerp(lipSync_.weightEe, saturate((scores[3] / sumS) * openGain * 1.35f), 0.52f);
    lipSync_.weightOh = lerp(lipSync_.weightOh, saturate((scores[4] / sumS) * openGain * 1.35f), 0.52f);
}

} // namespace sakura
