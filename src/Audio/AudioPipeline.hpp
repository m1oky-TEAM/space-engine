// File: src/Audio/AudioPipeline.hpp
#pragma once

#include "../../Engine/API/SpaceEngineCAPI.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace SpaceEngine::Audio {

constexpr uint32_t kMasterSampleRate = 48000;
constexpr uint16_t kMasterChannels = 2;
constexpr float kMinVoiceRmsThreshold = 0.004f;

struct WavAudio {
    uint32_t sampleRate = kMasterSampleRate;
    uint16_t channels = kMasterChannels;
    std::vector<float> samples; // interleaved [-1.0, 1.0]

    double durationSeconds() const {
        if (sampleRate == 0 || channels == 0) return 0.0;
        return static_cast<double>(samples.size() / channels) / static_cast<double>(sampleRate);
    }
    std::size_t frameCount() const {
        return (channels > 0) ? (samples.size() / channels) : 0;
    }
};

struct WavMetrics {
    double durationSec = 0.0;
    float peakAbs = 0.0f;
    float rms = 0.0f;
    float activeRms = 0.0f;
    float rmsDb = -120.0f;
    bool validNonSilent = false;
};

struct LipSyncFrame {
    int frame = 0;
    double timeSec = 0.0;
    float openness = 0.0f;   // [0..1]
    float energy = 0.0f;     // [0..1]
    float emphasis = 0.0f;   // [0..1] loud syllable accent for head/brow beats
    std::string phoneme = "idle"; // idle, A, E, O, U, M, shout, grit
};

struct VoiceCueInput {
    std::string id;
    std::string actorId;
    std::string speakerLabel;
    std::string text;
    std::string emotion = "calm";
    std::filesystem::path wavPath;
    double startSec = 0.0;
    double actualDurationSec = 0.0;
    float gain = 1.0f;
    float pan = 0.0f; // -1 left .. +1 right
};

struct SfxCueInput {
    std::string id;
    std::filesystem::path wavPath;
    double startSec = 0.0;
    float gain = 0.85f;
    float pan = 0.0f;
};

struct BreathCueInput {
    std::string id;
    std::string actorId;
    std::string type = "pushup_exhale";
    std::string phase = "exhale"; // inhale | exhale
    std::filesystem::path wavPath;
    double startSec = 0.0;
    double actualDurationSec = 0.0;
    float intensity = 0.85f;
    float gain = 0.65f;
    float pan = 0.0f;
};

struct MusicBedInput {
    std::filesystem::path wavPath;
    double startSec = 0.0;
    float gain = 0.35f;
    float duckDb = -10.0f;
    bool loop = true;
};

struct AudioMixReport {
    double totalDurationSec = 0.0;
    float masterRms = 0.0f;
    float masterPeak = 0.0f;
    int voiceLineCount = 0;
    int lipSyncFrameCount = 0;
};

class AudioPipeline {
public:
    static bool LoadWavFile(const std::filesystem::path& path, WavAudio& outAudio, std::string& outError);
    static bool SaveWavFile16Bit(const std::filesystem::path& path, const WavAudio& audio, std::string& outError);
    static WavAudio ResampleTo48kStereo(const WavAudio& input);
    static WavMetrics AnalyzeMetrics(const WavAudio& audio, float minRmsThreshold = kMinVoiceRmsThreshold);

    // Deterministic spectral lip-sync analysis on mono/stereo float PCM
    static std::vector<LipSyncFrame> AnalyzeLipSyncTrack(
        const WavAudio& audio48k,
        double clipStartSec,
        int fps,
        const std::string& emotion);

    // Full master mix + hard anti-silence check + speech clarity DSP + lipsync.json + subtitles.json + breaths.json
    static SEStatus BuildMasterAudioAndLipSync(
        const std::filesystem::path& projectRoot,
        std::vector<VoiceCueInput>& voiceCues,
        const std::vector<SfxCueInput>& sfxCues,
        const std::vector<MusicBedInput>& musicBeds,
        int fps,
        double minSceneDurationSec,
        AudioMixReport& outReport,
        std::string& outError,
        std::vector<BreathCueInput>* breathCues = nullptr);

    // Build from project's audio_script.json (expects TTS wav files already generated or checks hard gate)
    static SEStatus BuildFromProjectManifest(
        const std::filesystem::path& projectRoot,
        int fps,
        AudioMixReport& outReport,
        std::string& outError);
};

} // namespace SpaceEngine::Audio
