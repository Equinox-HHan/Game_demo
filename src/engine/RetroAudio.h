#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

namespace retro {

enum class SfxId {
    MenuMove = 0,
    MenuSelect,
    Jump,
    Coin,
    Stomp,
    BrickBump,
    Rotate,
    HardDrop,
    LineClear,
    TetrisClear,
    EatFood,
    GoldenApple,
    PowerToast,
    GameOver,
    StageClear,
    ShopBuy,
    ShopError,
    ItemFlame,
    ItemSlowdown,
    ItemRewind,
    ItemStar,
    Count
};

// 零外部依赖 8-bit 芯片音效合成器
// 纯内存实时合成方波 / 三角波 / LFSR 噪声 PCM，Windows 通过已链接的 winmm 异步输出，POSIX/无头模式安全静默降级
class RetroAudio {
public:
    static RetroAudio& Instance();

    void Init();
    void Shutdown();

    void LoadFromDatabase();
    void Play(SfxId id);
    void SilenceAll();

    void SetMuted(bool muted, bool persist = true);
    bool IsMuted() const { return muted_; }
    void ToggleMute(bool persist = true);

    bool IsSynthesized() const { return synthesized_; }
    size_t GetClipSampleCount(SfxId id) const;

    ~RetroAudio();

private:
    RetroAudio() = default;
    RetroAudio(const RetroAudio&) = delete;
    RetroAudio& operator=(const RetroAudio&) = delete;

    void SynthesizeAllClips();

    static constexpr int kSampleRate = 22050;
    static constexpr int kVoiceCount = 4;

    bool synthesized_ = false;
    bool hardware_ready_ = false;
    bool muted_ = false;

    std::array<std::vector<int16_t>, static_cast<size_t>(SfxId::Count)> clips_;
    mutable std::mutex mutex_;

#if defined(_WIN32) || defined(_WIN64)
    struct WinVoice;
    std::vector<WinVoice> voices_;
#endif
};

} // namespace retro
