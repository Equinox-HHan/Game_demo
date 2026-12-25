#include "engine/RetroAudio.h"
#include "engine/TerminalDriver.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cmath>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace retro {

namespace {

enum class WaveType {
    Square,
    Pulse25,
    Triangle,
    Noise
};

struct ToneSegment {
    WaveType wave;
    float freq_start;
    float freq_end;
    float duration_sec;
    float volume; // 0.0 ~ 1.0
};

void AppendSegment(std::vector<int16_t>& out, const ToneSegment& seg, int sample_rate) {
    int count = std::max(1, static_cast<int>(seg.duration_sec * static_cast<float>(sample_rate)));
    size_t base = out.size();
    out.resize(base + static_cast<size_t>(count));

    double phase = 0.0;
    uint32_t lfsr = 0xACE1u;

    for (int i = 0; i < count; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(count);
        float freq = seg.freq_start + (seg.freq_end - seg.freq_start) * t;
        phase += static_cast<double>(freq) / static_cast<double>(sample_rate);
        if (phase >= 1.0) phase -= std::floor(phase);

        float raw = 0.0f;
        switch (seg.wave) {
            case WaveType::Square:
                raw = (phase < 0.5) ? 1.0f : -1.0f;
                break;
            case WaveType::Pulse25:
                raw = (phase < 0.25) ? 1.0f : -1.0f;
                break;
            case WaveType::Triangle:
                raw = static_cast<float>(phase < 0.5 ? (phase * 4.0 - 1.0) : (3.0 - phase * 4.0));
                break;
            case WaveType::Noise: {
                // 经典 8-bit 伪随机噪声（按频率分频保持颗粒质感）
                if ((i % std::max(1, static_cast<int>(sample_rate / std::max(200.0f, freq)))) == 0) {
                    uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
                    lfsr = (lfsr >> 1) | (bit << 15);
                }
                raw = (lfsr & 1u) ? 0.9f : -0.9f;
                break;
            }
        }

        // 平滑包络：极短起音防止爆音 + 线性衰减
        float env = 1.0f - t * 0.85f;
        if (i < 32) {
            env *= static_cast<float>(i) / 32.0f;
        }
        float sample = raw * seg.volume * env * 14000.0f;
        int clamped = std::clamp(static_cast<int>(sample), -32767, 32767);
        out[base + static_cast<size_t>(i)] = static_cast<int16_t>(clamped);
    }
}

std::vector<int16_t> BuildClip(std::initializer_list<ToneSegment> segs, int sample_rate) {
    std::vector<int16_t> pcm;
    for (const auto& s : segs) {
        AppendSegment(pcm, s, sample_rate);
    }
    return pcm;
}

} // namespace

#if defined(_WIN32) || defined(_WIN64)
struct RetroAudio::WinVoice {
    HWAVEOUT handle = nullptr;
    WAVEHDR header{};
    bool prepared = false;
};
#endif

RetroAudio& RetroAudio::Instance() {
    static RetroAudio instance;
    return instance;
}

RetroAudio::~RetroAudio() {
    Shutdown();
}

void RetroAudio::SynthesizeAllClips() {
    if (synthesized_) return;

    auto set = [&](SfxId id, std::initializer_list<ToneSegment> segs) {
        clips_[static_cast<size_t>(id)] = BuildClip(segs, kSampleRate);
    };

    set(SfxId::MenuMove,    {{WaveType::Pulse25, 600.0f, 760.0f, 0.038f, 0.35f}});
    set(SfxId::MenuSelect,  {{WaveType::Square, 523.0f, 523.0f, 0.045f, 0.45f},
                             {WaveType::Square, 784.0f, 820.0f, 0.075f, 0.48f}});
    set(SfxId::Jump,        {{WaveType::Pulse25, 240.0f, 640.0f, 0.105f, 0.48f}});
    set(SfxId::Coin,        {{WaveType::Square, 988.0f, 988.0f, 0.055f, 0.45f},
                             {WaveType::Square, 1319.0f, 1319.0f, 0.130f, 0.45f}});
    set(SfxId::Stomp,       {{WaveType::Triangle, 280.0f, 90.0f, 0.095f, 0.72f}});
    set(SfxId::BrickBump,   {{WaveType::Triangle, 165.0f, 85.0f, 0.065f, 0.65f},
                             {WaveType::Noise, 900.0f, 400.0f, 0.025f, 0.25f}});
    set(SfxId::Rotate,      {{WaveType::Pulse25, 500.0f, 640.0f, 0.032f, 0.30f}});
    set(SfxId::HardDrop,    {{WaveType::Triangle, 155.0f, 68.0f, 0.065f, 0.70f}});
    set(SfxId::LineClear,   {{WaveType::Square, 523.0f, 523.0f, 0.055f, 0.48f},
                             {WaveType::Square, 659.0f, 659.0f, 0.055f, 0.48f},
                             {WaveType::Square, 784.0f, 800.0f, 0.090f, 0.50f}});
    set(SfxId::TetrisClear, {{WaveType::Square, 523.0f, 523.0f, 0.060f, 0.52f},
                             {WaveType::Square, 659.0f, 659.0f, 0.060f, 0.52f},
                             {WaveType::Square, 784.0f, 784.0f, 0.065f, 0.54f},
                             {WaveType::Square, 1047.0f, 1060.0f, 0.155f, 0.56f}});
    set(SfxId::EatFood,     {{WaveType::Pulse25, 440.0f, 880.0f, 0.075f, 0.45f}});
    set(SfxId::GoldenApple, {{WaveType::Square, 659.0f, 659.0f, 0.045f, 0.48f},
                             {WaveType::Square, 880.0f, 880.0f, 0.045f, 0.48f},
                             {WaveType::Square, 1047.0f, 1047.0f, 0.050f, 0.50f},
                             {WaveType::Square, 1319.0f, 1319.0f, 0.095f, 0.50f}});
    set(SfxId::PowerToast,  {{WaveType::Pulse25, 740.0f, 988.0f, 0.100f, 0.40f}});
    set(SfxId::GameOver,    {{WaveType::Square, 392.0f, 360.0f, 0.105f, 0.50f},
                             {WaveType::Square, 330.0f, 300.0f, 0.115f, 0.50f},
                             {WaveType::Triangle, 260.0f, 130.0f, 0.190f, 0.65f}});
    set(SfxId::StageClear,  {{WaveType::Square, 523.0f, 523.0f, 0.075f, 0.50f},
                             {WaveType::Square, 659.0f, 659.0f, 0.075f, 0.50f},
                             {WaveType::Square, 784.0f, 784.0f, 0.075f, 0.52f},
                             {WaveType::Square, 1047.0f, 1047.0f, 0.090f, 0.54f},
                             {WaveType::Square, 1319.0f, 1319.0f, 0.180f, 0.55f}});
    set(SfxId::ShopBuy,     {{WaveType::Square, 784.0f, 784.0f, 0.050f, 0.45f},
                             {WaveType::Square, 1047.0f, 1047.0f, 0.055f, 0.48f},
                             {WaveType::Square, 1568.0f, 1600.0f, 0.110f, 0.50f}});
    set(SfxId::ShopError,   {{WaveType::Square, 170.0f, 150.0f, 0.055f, 0.45f},
                             {WaveType::Square, 130.0f, 110.0f, 0.085f, 0.48f}});
    set(SfxId::ItemFlame,   {{WaveType::Noise, 1600.0f, 650.0f, 0.110f, 0.55f},
                             {WaveType::Square, 140.0f, 95.0f, 0.095f, 0.48f},
                             {WaveType::Noise, 950.0f, 380.0f, 0.130f, 0.45f}});
    set(SfxId::ItemSlowdown,{{WaveType::Triangle, 720.0f, 320.0f, 0.130f, 0.55f},
                             {WaveType::Square, 320.0f, 160.0f, 0.160f, 0.45f}});
    set(SfxId::ItemRewind,  {{WaveType::Pulse25, 280.0f, 440.0f, 0.045f, 0.45f},
                             {WaveType::Pulse25, 440.0f, 680.0f, 0.045f, 0.48f},
                             {WaveType::Pulse25, 680.0f, 1040.0f, 0.055f, 0.50f},
                             {WaveType::Pulse25, 1040.0f, 1480.0f, 0.075f, 0.48f}});
    set(SfxId::ItemStar,    {{WaveType::Square, 659.0f, 659.0f, 0.045f, 0.48f},
                             {WaveType::Square, 784.0f, 784.0f, 0.045f, 0.48f},
                             {WaveType::Square, 1047.0f, 1047.0f, 0.045f, 0.50f},
                             {WaveType::Square, 1319.0f, 1319.0f, 0.050f, 0.52f},
                             {WaveType::Square, 1568.0f, 1620.0f, 0.105f, 0.52f}});

    synthesized_ = true;
}

void RetroAudio::LoadFromDatabase() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (LocalDatabase::Instance().IsOpen()) {
        muted_ = (LocalDatabase::Instance().GetConfig("audio_muted", "0") == "1");
    }
}

void RetroAudio::Init() {
    std::lock_guard<std::mutex> lock(mutex_);
    SynthesizeAllClips();

    // 仅在交互终端已初始化时打开硬件音频输出，无头自测安全静默跳过
    if (!TerminalDriver::Instance().IsInitialized()) {
        return;
    }

#if defined(_WIN32) || defined(_WIN64)
    if (hardware_ready_) return;

    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = static_cast<DWORD>(kSampleRate);
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = wf.nChannels * (wf.wBitsPerSample / 8);
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;

    voices_.clear();
    voices_.resize(kVoiceCount);
    int opened = 0;
    for (int i = 0; i < kVoiceCount; ++i) {
        if (waveOutOpen(&voices_[i].handle, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
            opened++;
        } else {
            voices_[i].handle = nullptr;
        }
    }
    hardware_ready_ = (opened > 0);
#else
    hardware_ready_ = false;
#endif
}

void RetroAudio::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
#if defined(_WIN32) || defined(_WIN64)
    for (auto& v : voices_) {
        if (v.handle) {
            waveOutReset(v.handle);
            if (v.prepared) {
                waveOutUnprepareHeader(v.handle, &v.header, sizeof(WAVEHDR));
                v.prepared = false;
            }
            waveOutClose(v.handle);
            v.handle = nullptr;
        }
    }
    voices_.clear();
#endif
    hardware_ready_ = false;
}

void RetroAudio::SilenceAll() {
    std::lock_guard<std::mutex> lock(mutex_);
#if defined(_WIN32) || defined(_WIN64)
    for (auto& v : voices_) {
        if (v.handle) {
            waveOutReset(v.handle);
        }
    }
#endif
}

void RetroAudio::SetMuted(bool muted, bool persist) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        muted_ = muted;
    }
    if (muted) {
        SilenceAll();
    }
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("audio_muted", muted ? "1" : "0");
    }
}

void RetroAudio::ToggleMute(bool persist) {
    SetMuted(!IsMuted(), persist);
}

size_t RetroAudio::GetClipSampleCount(SfxId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(SfxId::Count)) return 0;
    return clips_[idx].size();
}

void RetroAudio::Play(SfxId id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (muted_ || !hardware_ready_ || !synthesized_) return;

    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(SfxId::Count)) return;
    const auto& pcm = clips_[idx];
    if (pcm.empty()) return;

#if defined(_WIN32) || defined(_WIN64)
    for (auto& v : voices_) {
        if (!v.handle) continue;
        bool is_free = !v.prepared || ((v.header.dwFlags & WHDR_DONE) != 0);
        if (!is_free) continue;

        if (v.prepared) {
            waveOutUnprepareHeader(v.handle, &v.header, sizeof(WAVEHDR));
            v.prepared = false;
        }

        v.header = WAVEHDR{};
        v.header.lpData = reinterpret_cast<LPSTR>(const_cast<int16_t*>(pcm.data()));
        v.header.dwBufferLength = static_cast<DWORD>(pcm.size() * sizeof(int16_t));
        if (waveOutPrepareHeader(v.handle, &v.header, sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
            v.prepared = true;
            waveOutWrite(v.handle, &v.header, sizeof(WAVEHDR));
        }
        return;
    }
#endif
}

} // namespace retro
