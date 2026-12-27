// File: src/Audio/AudioPipeline.cpp
#include "AudioPipeline.hpp"
#include "../Project/ProjectManager.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

namespace SpaceEngine::Audio {

using json = nlohmann::json;

namespace {

constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;

uint16_t ReadLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void WriteLE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void WriteLE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

// Goertzel filter magnitude at target frequency (fast, zero-dependency spectral band power)
float GoertzelBandEnergy(const float* mono, std::size_t n, uint32_t sampleRate, float freqHz) {
    if (n == 0 || sampleRate == 0) return 0.0f;
    const double k = std::floor(0.5 + (static_cast<double>(n) * static_cast<double>(freqHz)) / static_cast<double>(sampleRate));
    const double omega = (kTwoPi * k) / static_cast<double>(n);
    const double coeff = 2.0 * std::cos(omega);
    double sPrev = 0.0;
    double sPrev2 = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        // Hann window for clean spectral sidelobes
        const double win = 0.5 * (1.0 - std::cos((kTwoPi * static_cast<double>(i)) / static_cast<double>(n - 1)));
        const double s = static_cast<double>(mono[i]) * win + coeff * sPrev - sPrev2;
        sPrev2 = sPrev;
        sPrev = s;
    }
    const double power = sPrev2 * sPrev2 + sPrev * sPrev - coeff * sPrev * sPrev2;
    return static_cast<float>(std::sqrt(std::max(power, 0.0)) / static_cast<double>(n));
}

struct BiquadFilter {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

    static BiquadFilter MakeHighPass(double freqHz, double q, double sampleRate) {
        BiquadFilter f;
        const double w0 = kTwoPi * freqHz / sampleRate;
        const double cs = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        f.b0 = ((1.0 + cs) * 0.5) / a0;
        f.b1 = (-(1.0 + cs)) / a0;
        f.b2 = ((1.0 + cs) * 0.5) / a0;
        f.a1 = (-2.0 * cs) / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }

    static BiquadFilter MakePeakingEq(double freqHz, double q, double gainDb, double sampleRate) {
        BiquadFilter f;
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = kTwoPi * freqHz / sampleRate;
        const double cs = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        f.b0 = (1.0 + alpha * A) / a0;
        f.b1 = (-2.0 * cs) / a0;
        f.b2 = (1.0 - alpha * A) / a0;
        f.a1 = (-2.0 * cs) / a0;
        f.a2 = (1.0 - alpha / A) / a0;
        return f;
    }

    static BiquadFilter MakeLowPass(double freqHz, double q, double sampleRate) {
        BiquadFilter f;
        const double w0 = kTwoPi * freqHz / sampleRate;
        const double cs = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        f.b0 = ((1.0 - cs) * 0.5) / a0;
        f.b1 = (1.0 - cs) / a0;
        f.b2 = ((1.0 - cs) * 0.5) / a0;
        f.a1 = (-2.0 * cs) / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }

    static BiquadFilter MakeBandPass(double freqHz, double q, double sampleRate) {
        BiquadFilter f;
        const double w0 = kTwoPi * freqHz / sampleRate;
        const double cs = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        f.b0 = alpha / a0;
        f.b1 = 0.0;
        f.b2 = -alpha / a0;
        f.a1 = (-2.0 * cs) / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }

    float Process(float in) {
        const double x = static_cast<double>(in);
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return static_cast<float>(y);
    }
};

// Clean broadcast speech chain: 85 Hz HPF + 3.0 kHz clarity boost (+2.5 dB) + soft dynamic de-esser @ 7.2 kHz
void ApplySpeechClarityChain(WavAudio& audio48k) {
    if (audio48k.sampleRate == 0 || audio48k.channels != 2 || audio48k.samples.empty()) return;
    const double sr = static_cast<double>(audio48k.sampleRate);
    BiquadFilter hpfL = BiquadFilter::MakeHighPass(85.0, 0.7071, sr);
    BiquadFilter hpfR = BiquadFilter::MakeHighPass(85.0, 0.7071, sr);
    BiquadFilter eqL  = BiquadFilter::MakePeakingEq(3000.0, 1.15, 2.5, sr);
    BiquadFilter eqR  = BiquadFilter::MakePeakingEq(3000.0, 1.15, 2.5, sr);
    BiquadFilter sibL = BiquadFilter::MakeBandPass(7200.0, 1.8, sr);
    BiquadFilter sibR = BiquadFilter::MakeBandPass(7200.0, 1.8, sr);

    const float att = std::exp(-1.0f / (0.004f * static_cast<float>(sr)));
    const float rel = std::exp(-1.0f / (0.045f * static_cast<float>(sr)));
    float sibEnvL = 0.0f;
    float sibEnvR = 0.0f;

    const std::size_t frames = audio48k.frameCount();
    for (std::size_t i = 0; i < frames; ++i) {
        float l = eqL.Process(hpfL.Process(audio48k.samples[i * 2u + 0u]));
        float r = eqR.Process(hpfR.Process(audio48k.samples[i * 2u + 1u]));

        // Soft dynamic de-esser attenuates excessive sibilant band without dulling speech
        const float sl = sibL.Process(l);
        const float srS = sibR.Process(r);
        const float ml = std::fabs(sl);
        const float mr = std::fabs(srS);
        sibEnvL = (ml > sibEnvL ? att : rel) * sibEnvL + (1.0f - (ml > sibEnvL ? att : rel)) * ml;
        sibEnvR = (mr > sibEnvR ? att : rel) * sibEnvR + (1.0f - (mr > sibEnvR ? att : rel)) * mr;

        constexpr float kSibThresh = 0.045f;
        if (sibEnvL > kSibThresh) {
            const float atten = std::clamp((sibEnvL - kSibThresh) * 3.8f, 0.0f, 0.42f);
            l -= sl * atten;
        }
        if (sibEnvR > kSibThresh) {
            const float atten = std::clamp((sibEnvR - kSibThresh) * 3.8f, 0.0f, 0.42f);
            r -= srS * atten;
        }
        audio48k.samples[i * 2u + 0u] = l;
        audio48k.samples[i * 2u + 1u] = r;
    }
}

// Warm organic breath shaping: 95 Hz rumble HPF + 2-stage 2.4 kHz Butterworth LPF (eliminates harsh hiss > 2.5 kHz)
void ApplyBreathWarmthChain(WavAudio& audio48k) {
    if (audio48k.sampleRate == 0 || audio48k.channels != 2 || audio48k.samples.empty()) return;
    const double sr = static_cast<double>(audio48k.sampleRate);
    BiquadFilter hpfL = BiquadFilter::MakeHighPass(95.0, 0.7071, sr);
    BiquadFilter hpfR = BiquadFilter::MakeHighPass(95.0, 0.7071, sr);
    BiquadFilter lp1L = BiquadFilter::MakeLowPass(2400.0, 0.7071, sr);
    BiquadFilter lp1R = BiquadFilter::MakeLowPass(2400.0, 0.7071, sr);
    BiquadFilter lp2L = BiquadFilter::MakeLowPass(2400.0, 0.7071, sr);
    BiquadFilter lp2R = BiquadFilter::MakeLowPass(2400.0, 0.7071, sr);

    const std::size_t frames = audio48k.frameCount();
    for (std::size_t i = 0; i < frames; ++i) {
        const float l = lp2L.Process(lp1L.Process(hpfL.Process(audio48k.samples[i * 2u + 0u])));
        const float r = lp2R.Process(lp1R.Process(hpfR.Process(audio48k.samples[i * 2u + 1u])));
        audio48k.samples[i * 2u + 0u] = l;
        audio48k.samples[i * 2u + 1u] = r;
    }
}

bool WriteTextFileAtomic(const std::filesystem::path& target, const std::string& content, std::string& outError) {
    std::error_code ec;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    auto tmp = target;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outError = "Failed to open file for writing: " + Project::ProjectManager::PathToUtf8(target);
            return false;
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            outError = "Write error for file: " + Project::ProjectManager::PathToUtf8(target);
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(target, ec);
        ec.clear();
        std::filesystem::rename(tmp, target, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            outError = "Failed to finalize atomic write: " + ec.message();
            return false;
        }
    }
    return true;
}

std::vector<std::string> SplitWords(const std::string& text) {
    std::istringstream iss(text);
    std::vector<std::string> words;
    std::string w;
    while (iss >> w) {
        words.push_back(w);
    }
    return words;
}

} // namespace

bool AudioPipeline::LoadWavFile(const std::filesystem::path& path, WavAudio& outAudio, std::string& outError) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        outError = "Cannot open WAV file: " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }
    const std::streamsize fileSize = ifs.tellg();
    if (fileSize < 44) {
        outError = "WAV file too small or empty (< 44 bytes): " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), fileSize)) {
        outError = "Failed reading WAV file: " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }

    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        outError = "Invalid RIFF/WAVE header in: " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }

    uint16_t audioFormat = 0;
    uint16_t numChannels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataSize = 0;

    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const uint8_t* chunkHdr = bytes.data() + offset;
        const uint32_t chunkSize = ReadLE32(chunkHdr + 4);
        offset += 8;
        if (offset + chunkSize > bytes.size()) {
            // Clamp truncated data chunk defensively if near EOF
            if (std::memcmp(chunkHdr, "data", 4) == 0 && offset < bytes.size()) {
                dataPtr = bytes.data() + offset;
                dataSize = static_cast<uint32_t>(bytes.size() - offset);
            }
            break;
        }
        if (std::memcmp(chunkHdr, "fmt ", 4) == 0 && chunkSize >= 16) {
            audioFormat   = ReadLE16(bytes.data() + offset + 0);
            numChannels   = ReadLE16(bytes.data() + offset + 2);
            sampleRate    = ReadLE32(bytes.data() + offset + 4);
            bitsPerSample = ReadLE16(bytes.data() + offset + 14);
            if (audioFormat == 0xFFFE && chunkSize >= 40) {
                // WAVE_FORMAT_EXTENSIBLE subformat GUID first 2 bytes
                audioFormat = ReadLE16(bytes.data() + offset + 24);
            }
        } else if (std::memcmp(chunkHdr, "data", 4) == 0) {
            dataPtr = bytes.data() + offset;
            dataSize = chunkSize;
        }
        offset += chunkSize + (chunkSize & 1u);
    }

    if (!dataPtr || dataSize == 0 || numChannels == 0 || numChannels > 8 || sampleRate < 8000 || sampleRate > 192000) {
        outError = "Unsupported or corrupted WAV format in: " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }

    WavAudio wav;
    wav.sampleRate = sampleRate;
    wav.channels = numChannels;

    if (audioFormat == 1 && bitsPerSample == 16) {
        const std::size_t sampleCount = dataSize / 2;
        wav.samples.resize(sampleCount);
        for (std::size_t i = 0; i < sampleCount; ++i) {
            const int16_t s = static_cast<int16_t>(ReadLE16(dataPtr + i * 2));
            wav.samples[i] = static_cast<float>(s) / 32768.0f;
        }
    } else if (audioFormat == 1 && bitsPerSample == 24) {
        const std::size_t sampleCount = dataSize / 3;
        wav.samples.resize(sampleCount);
        for (std::size_t i = 0; i < sampleCount; ++i) {
            int32_t v = static_cast<int32_t>(dataPtr[i * 3]) |
                        (static_cast<int32_t>(dataPtr[i * 3 + 1]) << 8) |
                        (static_cast<int32_t>(dataPtr[i * 3 + 2]) << 16);
            if (v & 0x800000) v |= ~0xFFFFFF;
            wav.samples[i] = static_cast<float>(v) / 8388608.0f;
        }
    } else if (audioFormat == 3 && bitsPerSample == 32) {
        const std::size_t sampleCount = dataSize / 4;
        wav.samples.resize(sampleCount);
        std::memcpy(wav.samples.data(), dataPtr, sampleCount * sizeof(float));
        for (float& s : wav.samples) {
            if (!std::isfinite(s)) s = 0.0f;
            s = std::clamp(s, -1.0f, 1.0f);
        }
    } else {
        outError = "Unsupported WAV encoding (need PCM 16/24-bit or Float32): " + Project::ProjectManager::PathToUtf8(path);
        return false;
    }

    outAudio = std::move(wav);
    return true;
}

bool AudioPipeline::SaveWavFile16Bit(const std::filesystem::path& path, const WavAudio& audio, std::string& outError) {
    if (audio.channels == 0 || audio.sampleRate == 0) {
        outError = "Invalid audio metadata for WAV output";
        return false;
    }
    const std::size_t numSamples = audio.samples.size();
    const uint32_t dataBytes = static_cast<uint32_t>(numSamples * sizeof(int16_t));
    const uint32_t byteRate = audio.sampleRate * audio.channels * 2u;
    const uint16_t blockAlign = static_cast<uint16_t>(audio.channels * 2u);

    std::vector<uint8_t> buf;
    buf.reserve(44 + dataBytes);
    buf.insert(buf.end(), {'R', 'I', 'F', 'F'});
    WriteLE32(buf, 36u + dataBytes);
    buf.insert(buf.end(), {'W', 'A', 'V', 'E'});
    buf.insert(buf.end(), {'f', 'm', 't', ' '});
    WriteLE32(buf, 16u);
    WriteLE16(buf, 1u); // PCM
    WriteLE16(buf, audio.channels);
    WriteLE32(buf, audio.sampleRate);
    WriteLE32(buf, byteRate);
    WriteLE16(buf, blockAlign);
    WriteLE16(buf, 16u);
    buf.insert(buf.end(), {'d', 'a', 't', 'a'});
    WriteLE32(buf, dataBytes);

    for (float s : audio.samples) {
        const float clamped = std::isfinite(s) ? std::clamp(s, -1.0f, 1.0f) : 0.0f;
        const int32_t q = static_cast<int32_t>(std::lrint(clamped * 32767.0f));
        const int16_t pcm = static_cast<int16_t>(std::clamp(q, -32768, 32767));
        WriteLE16(buf, static_cast<uint16_t>(pcm));
    }

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outError = "Cannot open WAV output file: " + Project::ProjectManager::PathToUtf8(path);
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        ofs.flush();
        if (!ofs.good()) {
            outError = "Failed writing WAV output file: " + Project::ProjectManager::PathToUtf8(path);
            return false;
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            outError = "Failed finalizing WAV output: " + ec.message();
            return false;
        }
    }
    return true;
}

WavAudio AudioPipeline::ResampleTo48kStereo(const WavAudio& input) {
    WavAudio out;
    out.sampleRate = kMasterSampleRate;
    out.channels = kMasterChannels;
    const std::size_t inFrames = input.frameCount();
    if (inFrames == 0 || input.sampleRate == 0 || input.channels == 0) return out;

    const double ratio = static_cast<double>(kMasterSampleRate) / static_cast<double>(input.sampleRate);
    const std::size_t outFrames = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(static_cast<double>(inFrames) * ratio)));
    out.samples.resize(outFrames * 2u, 0.0f);

    auto sampleAt = [&](std::size_t frameIdx, int ch) -> float {
        frameIdx = std::min(frameIdx, inFrames - 1);
        if (input.channels == 1) return input.samples[frameIdx];
        const int clampedCh = std::min<int>(ch, input.channels - 1);
        return input.samples[frameIdx * input.channels + static_cast<std::size_t>(clampedCh)];
    };

    for (std::size_t i = 0; i < outFrames; ++i) {
        const double srcPos = static_cast<double>(i) / ratio;
        const std::size_t i0 = static_cast<std::size_t>(srcPos);
        const std::size_t i1 = std::min(i0 + 1, inFrames - 1);
        const float frac = static_cast<float>(srcPos - static_cast<double>(i0));

        const float l = sampleAt(i0, 0) * (1.0f - frac) + sampleAt(i1, 0) * frac;
        const float r = sampleAt(i0, 1) * (1.0f - frac) + sampleAt(i1, 1) * frac;
        out.samples[i * 2u + 0u] = l;
        out.samples[i * 2u + 1u] = r;
    }
    return out;
}

WavMetrics AudioPipeline::AnalyzeMetrics(const WavAudio& audio, float minRmsThreshold) {
    WavMetrics m{};
    m.durationSec = audio.durationSeconds();
    if (audio.samples.empty()) return m;

    double sumSq = 0.0;
    float peak = 0.0f;
    for (float s : audio.samples) {
        const float a = std::fabs(s);
        if (a > peak) peak = a;
        sumSq += static_cast<double>(s) * static_cast<double>(s);
    }
    m.peakAbs = peak;
    m.rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(audio.samples.size())));

    // Active-window RMS over 20ms chunks above -45 dBFS (0.0056)
    const std::size_t framesPerWin = std::max<std::size_t>(1, audio.sampleRate / 50u);
    const std::size_t totalFrames = audio.frameCount();
    double activeSumSq = 0.0;
    std::size_t activeCount = 0;
    for (std::size_t f = 0; f < totalFrames; f += framesPerWin) {
        const std::size_t end = std::min(f + framesPerWin, totalFrames);
        double wSum = 0.0;
        std::size_t wCnt = 0;
        for (std::size_t i = f; i < end; ++i) {
            for (uint16_t c = 0; c < audio.channels; ++c) {
                const float v = audio.samples[i * audio.channels + c];
                wSum += static_cast<double>(v) * static_cast<double>(v);
                ++wCnt;
            }
        }
        const float wRms = (wCnt > 0) ? static_cast<float>(std::sqrt(wSum / static_cast<double>(wCnt))) : 0.0f;
        if (wRms > 0.0056f) {
            activeSumSq += wSum;
            activeCount += wCnt;
        }
    }
    m.activeRms = (activeCount > 0) ? static_cast<float>(std::sqrt(activeSumSq / static_cast<double>(activeCount))) : m.rms;
    m.rmsDb = (m.rms > 1e-7f) ? (20.0f * std::log10(m.rms)) : -120.0f;
    m.validNonSilent = (m.durationSec >= 0.08 && m.rms >= minRmsThreshold && m.peakAbs >= minRmsThreshold * 2.0f);
    return m;
}

std::vector<LipSyncFrame> AudioPipeline::AnalyzeLipSyncTrack(
    const WavAudio& audio48k,
    double clipStartSec,
    int fps,
    const std::string& emotion) {

    std::vector<LipSyncFrame> frames;
    if (audio48k.frameCount() == 0 || fps <= 0) return frames;

    // Downmix to mono for clean spectral analysis
    const std::size_t totalFrames = audio48k.frameCount();
    std::vector<float> mono(totalFrames, 0.0f);
    for (std::size_t i = 0; i < totalFrames; ++i) {
        if (audio48k.channels >= 2) {
            mono[i] = 0.5f * (audio48k.samples[i * audio48k.channels] + audio48k.samples[i * audio48k.channels + 1]);
        } else {
            mono[i] = audio48k.samples[i];
        }
    }

    const WavMetrics metrics = AnalyzeMetrics(audio48k);
    const float normRef = std::max(metrics.activeRms * 1.45f, 0.04f);
    const double dur = audio48k.durationSeconds();
    const int numVideoFrames = std::max(1, static_cast<int>(std::ceil(dur * static_cast<double>(fps))));
    const std::size_t winHalf = static_cast<std::size_t>(audio48k.sampleRate / 65u); // ~30ms full window

    const bool intenseEmotion = (emotion == "furious" || emotion == "angry");
    float prevOpen = 0.0f;
    float prevEnergy = 0.0f;
    std::string prevPhoneme = "idle";

    frames.reserve(static_cast<std::size_t>(numVideoFrames));

    for (int f = 0; f < numVideoFrames; ++f) {
        const double localT = static_cast<double>(f) / static_cast<double>(fps);
        const std::size_t center = std::min(static_cast<std::size_t>(localT * static_cast<double>(audio48k.sampleRate)), totalFrames - 1);
        const std::size_t startIdx = (center > winHalf) ? (center - winHalf) : 0;
        const std::size_t endIdx = std::min(center + winHalf, totalFrames);
        const std::size_t winLen = endIdx - startIdx;

        double sumSq = 0.0;
        for (std::size_t i = startIdx; i < endIdx; ++i) {
            sumSq += static_cast<double>(mono[i]) * static_cast<double>(mono[i]);
        }
        const float rms = (winLen > 0) ? static_cast<float>(std::sqrt(sumSq / static_cast<double>(winLen))) : 0.0f;
        const float rawEnergy = std::clamp(rms / normRef, 0.0f, 1.35f);

        // Spectral band probes for formant discrimination
        const float bLow  = GoertzelBandEnergy(mono.data() + startIdx, winLen, audio48k.sampleRate, 280.0f);
        const float bF1   = GoertzelBandEnergy(mono.data() + startIdx, winLen, audio48k.sampleRate, 720.0f);
        const float bF2   = GoertzelBandEnergy(mono.data() + startIdx, winLen, audio48k.sampleRate, 1750.0f);
        const float bHigh = GoertzelBandEnergy(mono.data() + startIdx, winLen, audio48k.sampleRate, 3900.0f);
        const float bSum  = bLow + bF1 + bF2 + bHigh + 1e-6f;

        const float rLow  = bLow / bSum;
        const float rF1   = bF1 / bSum;
        const float rF2   = bF2 / bSum;
        const float rHigh = bHigh / bSum;

        // Smooth openness with fast attack, gentle release
        const float targetOpen = (rawEnergy < 0.07f) ? 0.0f : std::clamp(std::pow(rawEnergy, 0.78f), 0.0f, 1.0f);
        const float smoothAlpha = (targetOpen > prevOpen) ? 0.65f : 0.42f;
        const float openness = prevOpen + (targetOpen - prevOpen) * smoothAlpha;

        // Detect syllable onset peaks for expressive head/brow emphasis
        const float onset = std::max(0.0f, rawEnergy - prevEnergy);
        const float emphasis = std::clamp(onset * 1.85f + (rawEnergy > 0.75f ? 0.35f : 0.0f), 0.0f, 1.0f);

        std::string phoneme = "idle";
        if (openness < 0.08f) {
            phoneme = (rawEnergy > 0.04f && rLow > 0.45f) ? "M" : "idle";
        } else if (intenseEmotion && rawEnergy > 0.82f) {
            phoneme = (rHigh > 0.24f) ? "grit" : "shout";
        } else if (rHigh > 0.32f && openness < 0.55f) {
            phoneme = "grit";
        } else if (rF1 >= rF2 && rF1 >= rLow && openness > 0.42f) {
            phoneme = "A";
        } else if (rF2 > rF1 && rF2 > rLow) {
            phoneme = "E";
        } else if (rLow > 0.44f && openness < 0.48f) {
            phoneme = "U";
        } else if (rLow + rF1 > 0.62f) {
            phoneme = "O";
        } else if (openness < 0.22f) {
            phoneme = "M";
        } else {
            phoneme = prevPhoneme == "idle" ? "A" : prevPhoneme;
        }

        LipSyncFrame lf;
        lf.frame = static_cast<int>(std::llround((clipStartSec + localT) * static_cast<double>(fps)));
        lf.timeSec = clipStartSec + localT;
        lf.openness = openness;
        lf.energy = std::clamp(rawEnergy, 0.0f, 1.0f);
        lf.emphasis = emphasis;
        lf.phoneme = phoneme;
        frames.push_back(std::move(lf));

        prevOpen = openness;
        prevEnergy = rawEnergy;
        prevPhoneme = phoneme;
    }

    return frames;
}

SEStatus AudioPipeline::BuildMasterAudioAndLipSync(
    const std::filesystem::path& projectRoot,
    std::vector<VoiceCueInput>& voiceCues,
    const std::vector<SfxCueInput>& sfxCues,
    const std::vector<MusicBedInput>& musicBeds,
    int fps,
    double minSceneDurationSec,
    AudioMixReport& outReport,
    std::string& outError,
    std::vector<BreathCueInput>* breathCues) {

    if (fps < 12 || fps > 120) {
        outError = "Invalid FPS for audio/lipsync pipeline";
        return SE_ERR_INVALID_ARG;
    }

    // 1. Load & strictly validate EVERY voice cue (Hard Anti-Silent-Video Gate)
    struct LoadedVoice {
        VoiceCueInput* cue = nullptr;
        WavAudio wav48k;
        WavMetrics metrics;
    };
    std::vector<LoadedVoice> loadedVoices;
    loadedVoices.reserve(voiceCues.size());

    double maxEndSec = std::max(minSceneDurationSec, 1.0);

    for (auto& vc : voiceCues) {
        WavAudio raw;
        if (!LoadWavFile(vc.wavPath, raw, outError)) {
            outError = "SILENT-VIDEO GUARD: Voice line '" + vc.id + "' failed to load: " + outError;
            return SE_ERR_IO;
        }
        WavAudio resampled = ResampleTo48kStereo(raw);
        ApplySpeechClarityChain(resampled);
        WavMetrics metrics = AnalyzeMetrics(resampled, kMinVoiceRmsThreshold);
        if (!metrics.validNonSilent) {
            std::ostringstream oss;
            oss << "SILENT-VIDEO GUARD: Voice line '" << vc.id << "' (" << vc.actorId
                << ") has insufficient audio energy (duration=" << metrics.durationSec
                << "s, rms=" << metrics.rms << ", peak=" << metrics.peakAbs
                << ", threshold=" << kMinVoiceRmsThreshold << "). Aborting to prevent silent video.";
            outError = oss.str();
            return SE_ERR_STATE;
        }
        vc.actualDurationSec = metrics.durationSec;
        maxEndSec = std::max(maxEndSec, vc.startSec + vc.actualDurationSec + 0.35);
        loadedVoices.push_back({&vc, std::move(resampled), metrics});
    }

    // Load SFX clips
    struct LoadedSfx {
        const SfxCueInput* cue = nullptr;
        WavAudio wav48k;
    };
    std::vector<LoadedSfx> loadedSfx;
    for (const auto& sc : sfxCues) {
        WavAudio raw;
        std::string sfxErr;
        if (!LoadWavFile(sc.wavPath, raw, sfxErr)) {
            outError = "SFX clip '" + sc.id + "' failed to load: " + sfxErr;
            return SE_ERR_IO;
        }
        WavAudio resampled = ResampleTo48kStereo(raw);
        maxEndSec = std::max(maxEndSec, sc.startSec + resampled.durationSeconds());
        loadedSfx.push_back({&sc, std::move(resampled)});
    }

    // Load optional breath & exertion cues (warmth-filtered to eliminate >2.5 kHz harsh hiss)
    struct LoadedBreath {
        BreathCueInput* cue = nullptr;
        WavAudio wav48k;
        WavMetrics metrics;
    };
    std::vector<LoadedBreath> loadedBreaths;
    if (breathCues) {
        for (auto& bc : *breathCues) {
            WavAudio raw;
            std::string brErr;
            if (!LoadWavFile(bc.wavPath, raw, brErr)) {
                outError = "Breath cue '" + bc.id + "' failed to load: " + brErr;
                return SE_ERR_IO;
            }
            WavAudio resampled = ResampleTo48kStereo(raw);
            ApplyBreathWarmthChain(resampled);
            WavMetrics brMetrics = AnalyzeMetrics(resampled, 0.0005f);
            bc.actualDurationSec = resampled.durationSeconds();
            maxEndSec = std::max(maxEndSec, bc.startSec + bc.actualDurationSec + 0.15);
            loadedBreaths.push_back({&bc, std::move(resampled), brMetrics});
        }
    }

    // Load music beds
    struct LoadedMusic {
        const MusicBedInput* bed = nullptr;
        WavAudio wav48k;
    };
    std::vector<LoadedMusic> loadedMusic;
    for (const auto& mb : musicBeds) {
        WavAudio raw;
        std::string mErr;
        if (!LoadWavFile(mb.wavPath, raw, mErr)) {
            outError = "Music/ambience track failed to load: " + mErr;
            return SE_ERR_IO;
        }
        loadedMusic.push_back({&mb, ResampleTo48kStereo(raw)});
    }

    const std::size_t totalFrames = static_cast<std::size_t>(std::ceil(maxEndSec * static_cast<double>(kMasterSampleRate)));
    std::vector<float> voiceBus(totalFrames * 2u, 0.0f);
    std::vector<float> breathBus(totalFrames * 2u, 0.0f);
    std::vector<float> sfxBus(totalFrames * 2u, 0.0f);
    std::vector<float> musicBus(totalFrames * 2u, 0.0f);

    // 2. Mix normalized dialogue onto voice bus + generate lip-sync per actor
    std::map<std::string, json> actorLipSyncMap;
    int totalLipFrames = 0;
    constexpr float kTargetVoiceRms = 0.16f; // approx -16 dBFS active speech RMS

    for (const auto& lv : loadedVoices) {
        const float normGain = std::clamp(kTargetVoiceRms / std::max(lv.metrics.activeRms, 0.01f), 0.35f, 4.0f) * lv.cue->gain;
        const float pan = std::clamp(lv.cue->pan, -1.0f, 1.0f);
        const float gainL = normGain * std::sqrt(0.5f * (1.0f - pan));
        const float gainR = normGain * std::sqrt(0.5f * (1.0f + pan));
        const std::size_t startFrame = static_cast<std::size_t>(std::max(0.0, lv.cue->startSec) * static_cast<double>(kMasterSampleRate));
        const std::size_t clipFrames = lv.wav48k.frameCount();

        for (std::size_t i = 0; i < clipFrames && (startFrame + i) < totalFrames; ++i) {
            const float l = lv.wav48k.samples[i * 2u + 0u];
            const float r = lv.wav48k.samples[i * 2u + 1u];
            voiceBus[(startFrame + i) * 2u + 0u] += l * gainL;
            voiceBus[(startFrame + i) * 2u + 1u] += r * gainR;
        }

        auto lipFrames = AnalyzeLipSyncTrack(lv.wav48k, lv.cue->startSec, fps, lv.cue->emotion);
        auto& arr = actorLipSyncMap[lv.cue->actorId];
        if (!arr.is_array()) arr = json::array();
        for (const auto& lf : lipFrames) {
            arr.push_back({
                {"frame", lf.frame},
                {"t", std::round(lf.timeSec * 1000.0) / 1000.0},
                {"open", std::round(lf.openness * 1000.0f) / 1000.0f},
                {"energy", std::round(lf.energy * 1000.0f) / 1000.0f},
                {"emphasis", std::round(lf.emphasis * 1000.0f) / 1000.0f},
                {"phoneme", lf.phoneme},
                {"cueId", lv.cue->id}
            });
            ++totalLipFrames;
        }
    }

    // 3. Mix SFX onto sfx bus
    for (const auto& ls : loadedSfx) {
        const float pan = std::clamp(ls.cue->pan, -1.0f, 1.0f);
        const float gainL = ls.cue->gain * std::sqrt(0.5f * (1.0f - pan));
        const float gainR = ls.cue->gain * std::sqrt(0.5f * (1.0f + pan));
        const std::size_t startFrame = static_cast<std::size_t>(std::max(0.0, ls.cue->startSec) * static_cast<double>(kMasterSampleRate));
        const std::size_t clipFrames = ls.wav48k.frameCount();
        for (std::size_t i = 0; i < clipFrames && (startFrame + i) < totalFrames; ++i) {
            sfxBus[(startFrame + i) * 2u + 0u] += ls.wav48k.samples[i * 2u + 0u] * gainL;
            sfxBus[(startFrame + i) * 2u + 1u] += ls.wav48k.samples[i * 2u + 1u] * gainR;
        }
    }

    // 3b. Mix organic breath & effort cues with strict Per-Actor Voice-Priority Gate & Cross-Actor Ducking:
    //   - Self speech + ±0.15s guard: breath is muted (40ms cosine fade-out/in) or completely skipped!
    //   - Other actor speaking: breath smoothly ducks by -12 dB so background panting never competes with dialogue.
    //   - Base breath level normalized to ~-11 dB below dialogue so breathing feels natural, never louder than voice.
    struct ActiveBreathEvent {
        std::string id;
        std::string actorId;
        std::string type;
        std::string phase;
        double startSec = 0.0;
        double endSec = 0.0;
        float intensity = 0.85f;
        bool duckedByOtherActor = false;
    };
    std::vector<ActiveBreathEvent> emittedBreaths;
    int skippedSelfOverlapBreaths = 0;

    constexpr double kSelfSpeechGuardSec = 0.15;   // 150ms safety guard before & after actor's own speech
    constexpr double kSelfGateFadeSec    = 0.040;  // 40ms smooth cosine fade-out / fade-in at guard boundary
    constexpr double kOtherDuckFadeSec   = 0.065;  // 65ms smooth cross-actor ducking ramp
    constexpr float  kOtherActorDuckLin  = 0.2512f; // -12.0 dB attenuation while another actor speaks
    constexpr float  kTargetBreathRms    = 0.045f; // ~ -11.0 dB relative to kTargetVoiceRms (0.16)

    auto evalSelfSpeechGate = [&](const std::string& actorId, double tSec) -> float {
        float gate = 1.0f;
        for (const auto& lv : loadedVoices) {
            if (lv.cue->actorId != actorId) continue;
            const double muteStart = lv.cue->startSec - kSelfSpeechGuardSec;
            const double muteEnd   = lv.cue->startSec + lv.cue->actualDurationSec + kSelfSpeechGuardSec;
            if (tSec >= muteStart && tSec <= muteEnd) {
                return 0.0f;
            }
            if (tSec >= muteStart - kSelfGateFadeSec && tSec < muteStart) {
                const double u = (muteStart - tSec) / kSelfGateFadeSec; // 1 -> 0 as approaching muteStart
                const float g = static_cast<float>(0.5 * (1.0 - std::cos(kPi * std::clamp(u, 0.0, 1.0))));
                gate = std::min(gate, g);
            } else if (tSec > muteEnd && tSec <= muteEnd + kSelfGateFadeSec) {
                const double u = (tSec - muteEnd) / kSelfGateFadeSec; // 0 -> 1 after muteEnd
                const float g = static_cast<float>(0.5 * (1.0 - std::cos(kPi * std::clamp(u, 0.0, 1.0))));
                gate = std::min(gate, g);
            }
        }
        return gate;
    };

    auto evalOtherActorDuck = [&](const std::string& actorId, double tSec) -> float {
        float duck = 1.0f;
        for (const auto& lv : loadedVoices) {
            if (lv.cue->actorId == actorId) continue;
            const double dStart = lv.cue->startSec - 0.04;
            const double dEnd   = lv.cue->startSec + lv.cue->actualDurationSec + 0.08;
            if (tSec >= dStart && tSec <= dEnd) {
                duck = std::min(duck, kOtherActorDuckLin);
            } else if (tSec >= dStart - kOtherDuckFadeSec && tSec < dStart) {
                const double u = (tSec - (dStart - kOtherDuckFadeSec)) / kOtherDuckFadeSec; // 0 -> 1
                const float blend = static_cast<float>(0.5 * (1.0 - std::cos(kPi * std::clamp(u, 0.0, 1.0))));
                duck = std::min(duck, 1.0f - blend * (1.0f - kOtherActorDuckLin));
            } else if (tSec > dEnd && tSec <= dEnd + kOtherDuckFadeSec) {
                const double u = (tSec - dEnd) / kOtherDuckFadeSec; // 0 -> 1
                const float blend = static_cast<float>(0.5 * (1.0 - std::cos(kPi * std::clamp(u, 0.0, 1.0))));
                duck = std::min(duck, kOtherActorDuckLin + blend * (1.0f - kOtherActorDuckLin));
            }
        }
        return duck;
    };

    for (const auto& lb : loadedBreaths) {
        const std::size_t startFrame = static_cast<std::size_t>(std::max(0.0, lb.cue->startSec) * static_cast<double>(kMasterSampleRate));
        const std::size_t clipFrames = lb.wav48k.frameCount();
        if (clipFrames == 0 || startFrame >= totalFrames) continue;

        // First scan audible unmuted span so fully-masked breaths are completely skipped
        std::size_t audibleCount = 0;
        std::size_t firstAudible = clipFrames;
        std::size_t lastAudible  = 0;
        bool anyOtherDuck = false;
        for (std::size_t i = 0; i < clipFrames && (startFrame + i) < totalFrames; ++i) {
            const double tSec = static_cast<double>(startFrame + i) / static_cast<double>(kMasterSampleRate);
            const float sg = evalSelfSpeechGate(lb.cue->actorId, tSec);
            if (sg > 0.05f) {
                ++audibleCount;
                if (firstAudible == clipFrames) firstAudible = i;
                lastAudible = i;
                if (evalOtherActorDuck(lb.cue->actorId, tSec) < 0.90f) {
                    anyOtherDuck = true;
                }
            }
        }
        const double audibleSec = static_cast<double>(audibleCount) / static_cast<double>(kMasterSampleRate);
        if (audibleSec < 0.10) {
            ++skippedSelfOverlapBreaths;
            continue;
        }

        const float activeRms = std::max(lb.metrics.activeRms, 0.008f);
        const float normBreathGain = std::clamp(kTargetBreathRms / activeRms, 0.12f, 1.45f) * std::clamp(lb.cue->gain, 0.0f, 1.2f);
        const float pan = std::clamp(lb.cue->pan, -1.0f, 1.0f);
        const float gainL = normBreathGain * std::sqrt(0.5f * (1.0f - pan));
        const float gainR = normBreathGain * std::sqrt(0.5f * (1.0f + pan));

        for (std::size_t i = 0; i < clipFrames && (startFrame + i) < totalFrames; ++i) {
            const double tSec = static_cast<double>(startFrame + i) / static_cast<double>(kMasterSampleRate);
            const float sg = evalSelfSpeechGate(lb.cue->actorId, tSec);
            if (sg <= 1e-5f) continue;
            const float od = evalOtherActorDuck(lb.cue->actorId, tSec);
            const float mod = sg * od;
            breathBus[(startFrame + i) * 2u + 0u] += lb.wav48k.samples[i * 2u + 0u] * gainL * mod;
            breathBus[(startFrame + i) * 2u + 1u] += lb.wav48k.samples[i * 2u + 1u] * gainR * mod;
        }

        ActiveBreathEvent ev;
        ev.id = lb.cue->id;
        ev.actorId = lb.cue->actorId;
        ev.type = lb.cue->type;
        ev.phase = lb.cue->phase;
        ev.startSec = static_cast<double>(startFrame + firstAudible) / static_cast<double>(kMasterSampleRate);
        ev.endSec   = static_cast<double>(startFrame + lastAudible + 1) / static_cast<double>(kMasterSampleRate);
        ev.intensity = lb.cue->intensity * (anyOtherDuck ? 0.65f : 1.0f);
        ev.duckedByOtherActor = anyOtherDuck;
        emittedBreaths.push_back(std::move(ev));
    }

    // 4. Compute smooth speech activity envelope for automatic music ducking
    std::vector<float> duckGain(totalFrames, 1.0f);
    {
        float env = 0.0f;
        const float attCoeff = std::exp(-1.0f / (0.025f * static_cast<float>(kMasterSampleRate)));
        const float relCoeff = std::exp(-1.0f / (0.280f * static_cast<float>(kMasterSampleRate)));
        for (std::size_t i = 0; i < totalFrames; ++i) {
            const float mag = 0.5f * (std::fabs(voiceBus[i * 2u]) + std::fabs(voiceBus[i * 2u + 1u]));
            const float coeff = (mag > env) ? attCoeff : relCoeff;
            env = coeff * env + (1.0f - coeff) * mag;
            const float speechFactor = std::clamp((env - 0.012f) / 0.06f, 0.0f, 1.0f);
            duckGain[i] = speechFactor;
        }
    }

    // 5. Mix music beds with automatic ducking under speech
    for (const auto& lm : loadedMusic) {
        const std::size_t clipFrames = lm.wav48k.frameCount();
        if (clipFrames == 0) continue;
        const std::size_t startFrame = static_cast<std::size_t>(std::max(0.0, lm.bed->startSec) * static_cast<double>(kMasterSampleRate));
        const float minDuckLinear = std::pow(10.0f, std::clamp(lm.bed->duckDb, -24.0f, 0.0f) / 20.0f);

        for (std::size_t i = startFrame; i < totalFrames; ++i) {
            const std::size_t rel = i - startFrame;
            if (!lm.bed->loop && rel >= clipFrames) break;
            const std::size_t src = rel % clipFrames;
            const float duck = 1.0f - duckGain[i] * (1.0f - minDuckLinear);
            // Smooth 0.4s fade-out at end of timeline
            float endFade = 1.0f;
            const std::size_t tailFrames = kMasterSampleRate * 4u / 10u;
            if (totalFrames > tailFrames && i > totalFrames - tailFrames) {
                endFade = static_cast<float>(totalFrames - i) / static_cast<float>(tailFrames);
            }
            const float g = lm.bed->gain * duck * endFade;
            musicBus[i * 2u + 0u] += lm.wav48k.samples[src * 2u + 0u] * g;
            musicBus[i * 2u + 1u] += lm.wav48k.samples[src * 2u + 1u] * g;
        }
    }

    // 6. Sum buses + Master Soft-Knee Compressor & True-Peak Limiter (-1 dBFS)
    WavAudio master;
    master.sampleRate = kMasterSampleRate;
    master.channels = kMasterChannels;
    master.samples.resize(totalFrames * 2u, 0.0f);

    float compEnv = 0.0f;
    const float compAtt = std::exp(-1.0f / (0.010f * static_cast<float>(kMasterSampleRate)));
    const float compRel = std::exp(-1.0f / (0.120f * static_cast<float>(kMasterSampleRate)));
    constexpr float kThreshold = 0.28f; // ~ -11 dBFS
    constexpr float kRatio = 3.0f;
    constexpr float kMakeup = 1.18f;
    constexpr float kLimiterCeiling = 0.891f; // -1.0 dBFS

    for (std::size_t i = 0; i < totalFrames; ++i) {
        const float inL = voiceBus[i * 2u + 0u] + breathBus[i * 2u + 0u] + sfxBus[i * 2u + 0u] + musicBus[i * 2u + 0u];
        const float inR = voiceBus[i * 2u + 1u] + breathBus[i * 2u + 1u] + sfxBus[i * 2u + 1u] + musicBus[i * 2u + 1u];
        const float peak = std::max(std::fabs(inL), std::fabs(inR));

        const float coeff = (peak > compEnv) ? compAtt : compRel;
        compEnv = coeff * compEnv + (1.0f - coeff) * peak;

        float gainReduction = 1.0f;
        if (compEnv > kThreshold) {
            const float overDb = 20.0f * std::log10(compEnv / kThreshold);
            const float reducedDb = overDb * (1.0f - 1.0f / kRatio);
            gainReduction = std::pow(10.0f, -reducedDb / 20.0f);
        }

        const float outL = inL * gainReduction * kMakeup;
        const float outR = inR * gainReduction * kMakeup;

        // Smooth brickwall limiter
        auto limitSample = [](float x) -> float {
            const float ax = std::fabs(x);
            if (ax <= kLimiterCeiling * 0.85f) return x;
            return kLimiterCeiling * std::tanh(x / kLimiterCeiling);
        };
        master.samples[i * 2u + 0u] = limitSample(outL);
        master.samples[i * 2u + 1u] = limitSample(outR);
    }

    const WavMetrics masterMetrics = AnalyzeMetrics(master, 0.001f);
    if (!voiceCues.empty() && !masterMetrics.validNonSilent) {
        outError = "SILENT-VIDEO GUARD: Master audio mix evaluated to silence despite active dialogue cues.";
        return SE_ERR_STATE;
    }

    const std::filesystem::path audioDir = projectRoot / "audio";
    if (!SaveWavFile16Bit(audioDir / "master_mix.wav", master, outError)) {
        return SE_ERR_IO;
    }

    // 7. Write audio/lipsync.json
    json lipDoc = {
        {"schemaVersion", 1},
        {"fps", fps},
        {"durationSec", std::round(maxEndSec * 1000.0) / 1000.0},
        {"actors", json::object()}
    };
    for (auto& [actorId, arr] : actorLipSyncMap) {
        lipDoc["actors"][actorId] = std::move(arr);
    }
    if (!WriteTextFileAtomic(audioDir / "lipsync.json", lipDoc.dump(2) + "\n", outError)) {
        return SE_ERR_IO;
    }

    // 8. Write audio/subtitles.json built strictly from real measured voice durations
    json subArr = json::array();
    for (const auto& vc : voiceCues) {
        const auto words = SplitWords(vc.text);
        json wordTimings = json::array();
        const double dur = std::max(vc.actualDurationSec, 0.1);
        double totalWeight = 0.0;
        for (const auto& w : words) totalWeight += static_cast<double>(std::max<std::size_t>(w.size(), 2));
        double cursor = vc.startSec;
        for (const auto& w : words) {
            const double wDur = (totalWeight > 0.0)
                ? (dur * static_cast<double>(std::max<std::size_t>(w.size(), 2)) / totalWeight)
                : (dur / static_cast<double>(std::max<std::size_t>(words.size(), 1)));
            wordTimings.push_back({
                {"word", w},
                {"start", std::round(cursor * 1000.0) / 1000.0},
                {"end", std::round((cursor + wDur) * 1000.0) / 1000.0}
            });
            cursor += wDur;
        }
        subArr.push_back({
            {"id", vc.id},
            {"actorId", vc.actorId},
            {"speaker", vc.speakerLabel.empty() ? vc.actorId : vc.speakerLabel},
            {"text", vc.text},
            {"emotion", vc.emotion},
            {"start", std::round(vc.startSec * 1000.0) / 1000.0},
            {"end", std::round((vc.startSec + dur) * 1000.0) / 1000.0},
            {"words", std::move(wordTimings)}
        });
    }
    json subDoc = {
        {"schemaVersion", 1},
        {"durationSec", std::round(maxEndSec * 1000.0) / 1000.0},
        {"subtitles", std::move(subArr)}
    };
    if (!WriteTextFileAtomic(audioDir / "subtitles.json", subDoc.dump(2) + "\n", outError)) {
        return SE_ERR_IO;
    }

    // Emit synced breath timeline (audio/breaths.json) strictly from active non-overlapping breaths!
    json breathArr = json::array();
    for (const auto& ev : emittedBreaths) {
        breathArr.push_back({
            {"id", ev.id},
            {"actorId", ev.actorId},
            {"type", ev.type},
            {"phase", ev.phase},
            {"start", std::round(ev.startSec * 1000.0) / 1000.0},
            {"end", std::round(ev.endSec * 1000.0) / 1000.0},
            {"intensity", std::round(ev.intensity * 1000.0f) / 1000.0f},
            {"duckedByOtherActor", ev.duckedByOtherActor}
        });
    }
    json breathDoc = {
        {"schemaVersion", 1},
        {"durationSec", std::round(maxEndSec * 1000.0) / 1000.0},
        {"selfSpeechGuardSec", kSelfSpeechGuardSec},
        {"otherActorDuckDb", -12.0},
        {"skippedSelfOverlapCount", skippedSelfOverlapBreaths},
        {"breaths", std::move(breathArr)}
    };
    if (!WriteTextFileAtomic(audioDir / "breaths.json", breathDoc.dump(2) + "\n", outError)) {
        return SE_ERR_IO;
    }

    outReport.totalDurationSec = maxEndSec;
    outReport.masterRms = masterMetrics.rms;
    outReport.masterPeak = masterMetrics.peakAbs;
    outReport.voiceLineCount = static_cast<int>(voiceCues.size());
    outReport.lipSyncFrameCount = totalLipFrames;
    return SE_OK;
}

SEStatus AudioPipeline::BuildFromProjectManifest(
    const std::filesystem::path& projectRoot,
    int fps,
    AudioMixReport& outReport,
    std::string& outError) {

    const std::filesystem::path manifestPath = projectRoot / "audio_script.json";
    std::ifstream ifs(manifestPath, std::ios::binary);
    if (!ifs.is_open()) {
        outError = "Missing audio_script.json in project: " + Project::ProjectManager::PathToUtf8(manifestPath);
        return SE_ERR_NOT_FOUND;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    json doc = json::parse(ss.str(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        outError = "Invalid JSON in audio_script.json";
        return SE_ERR_JSON_SCHEMA;
    }

    double minDur = doc.value("durationSec", 10.0);
    std::vector<VoiceCueInput> voices;
    if (doc.contains("lines") && doc["lines"].is_array()) {
        for (const auto& item : doc["lines"]) {
            if (!item.is_object()) continue;
            VoiceCueInput vc;
            vc.id = item.value("id", "");
            vc.actorId = item.value("actor", "actor1");
            vc.speakerLabel = item.value("speaker", vc.actorId);
            vc.text = item.value("text", "");
            vc.emotion = item.value("emotion", "calm");
            vc.startSec = item.value("start", 0.0);
            vc.gain = item.value("gain", 1.0f);
            vc.pan = item.value("pan", 0.0f);
            std::string relWav = item.value("wavFile", "audio/lines/" + vc.id + ".wav");
            vc.wavPath = projectRoot / Project::ProjectManager::Utf8ToPath(relWav);
            voices.push_back(std::move(vc));
        }
    }

    std::vector<SfxCueInput> sfx;
    if (doc.contains("sfx") && doc["sfx"].is_array()) {
        for (const auto& item : doc["sfx"]) {
            if (!item.is_object()) continue;
            SfxCueInput sc;
            sc.id = item.value("id", "sfx");
            sc.startSec = item.value("start", 0.0);
            sc.gain = item.value("gain", 0.85f);
            sc.pan = item.value("pan", 0.0f);
            std::string relWav = item.value("wavFile", "audio/sfx/" + sc.id + ".wav");
            sc.wavPath = projectRoot / Project::ProjectManager::Utf8ToPath(relWav);
            sfx.push_back(std::move(sc));
        }
    }

    std::vector<BreathCueInput> breaths;
    if (doc.contains("breaths") && doc["breaths"].is_array()) {
        for (const auto& item : doc["breaths"]) {
            if (!item.is_object()) continue;
            BreathCueInput bc;
            bc.id = item.value("id", "breath");
            bc.actorId = item.value("actor", "actor1");
            bc.type = item.value("type", item.value("preset", "pushup_exhale"));
            const bool isInhale = (bc.type.find("inhale") != std::string::npos);
            bc.phase = item.value("phase", isInhale ? std::string("inhale") : std::string("exhale"));
            bc.startSec = item.value("start", 0.0);
            bc.intensity = item.value("intensity", 0.85f);
            bc.gain = item.value("gain", 0.65f);
            bc.pan = item.value("pan", 0.0f);
            std::string relWav = item.value("wavFile", "audio/breaths/" + bc.id + ".wav");
            bc.wavPath = projectRoot / Project::ProjectManager::Utf8ToPath(relWav);
            breaths.push_back(std::move(bc));
        }
    }

    std::vector<MusicBedInput> music;
    if (doc.contains("music") && doc["music"].is_array()) {
        for (const auto& item : doc["music"]) {
            if (!item.is_object()) continue;
            MusicBedInput mb;
            mb.startSec = item.value("start", 0.0);
            mb.gain = item.value("gain", 0.30f);
            mb.duckDb = item.value("duckDb", -10.0f);
            mb.loop = item.value("loop", true);
            std::string relWav = item.value("wavFile", "");
            if (!relWav.empty()) {
                mb.wavPath = projectRoot / Project::ProjectManager::Utf8ToPath(relWav);
                music.push_back(std::move(mb));
            }
        }
    }

    return BuildMasterAudioAndLipSync(projectRoot, voices, sfx, music, fps, minDur, outReport, outError, &breaths);
}

} // namespace SpaceEngine::Audio
