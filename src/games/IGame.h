#pragma once

#include "engine/TerminalDriver.h"
#include "engine/TerminalCanvas.h"
#include "engine/GhostReplay.h"
#include "engine/GameplayConfig.h"
#include <string>

namespace retro {

// 游戏局后战报与结算数据
struct GameReport {
    std::string game_id;
    int current_score = 0;
    int high_score = 0;
    int coins_earned = 0;
    bool is_new_record = false;
};

// 所有小游戏必须实现的统一生命周期抽象接口
class IGame {
public:
    virtual ~IGame() = default;

    // 初始化游戏画布尺寸与内部状态
    virtual void Init(int canvas_w, int canvas_h) = 0;

    // 终端窗口动态缩放时的自适应调整
    virtual void OnResize(int new_w, int new_h) {
        Init(new_w, new_h);
    }

    // 处理键盘输入事件
    virtual void HandleInput(KeyCode key) = 0;

    // 逻辑帧与物理更新 (dt 为秒数增量)
    virtual void Update(float dt) = 0;

    // 渲染游戏画面至双缓冲画布
    virtual void Render(TerminalCanvas& canvas) = 0;

    // 状态查询
    virtual bool IsGameOver() const = 0;
    virtual bool ShouldExit() const = 0;

    // 重新开局
    virtual void Reset() = 0;

    // 获取当前游戏结算数据
    virtual GameReport GetReport() const = 0;

    // 获取游戏唯一标识符 ("dino", "snake", "tetris", "mario")
    virtual std::string GetGameId() const = 0;

    // v1.1.0: 每日同种挑战与轨迹幽灵可选生命周期钩子（默认空实现，完全向后兼容）
    virtual void ConfigureChallenge(const ChallengeConfig& cfg) { (void)cfg; }
    virtual void SetGhostReplay(const GhostReplay* ghost) { (void)ghost; }
    virtual const GhostReplay* GetLastRecordedGhost() const { return nullptr; }
    virtual bool HasExportableGhost() const { return false; }
    virtual bool ExportLastGhost(std::string& out_path) {
        (void)out_path;
        return false;
    }
    virtual void SetGhostVisible(bool visible) { (void)visible; }
    virtual bool IsGhostVisible() const { return false; }
    virtual std::string GetLastExportedPath() const { return ""; }

    // v1.2.0: 速度挡位 / 增速系数 α / 场地尺寸配置与热刷新钩子
    virtual void SetGameplayOverride(const GameplayOverride& ov) { (void)ov; }
    virtual void RefreshGameplayConfig() {}

    // v1.5.1: 将新调优配置排队至下次 Reset() 生效，绝不篡改进行中的活跃对局参数
    virtual void QueueGameplayConfigForNextRun() {}
    virtual bool IsTuningMutatedInRun() const { return false; }

    // v1.4.1+: 当设置/说明书/老板键等全局覆盖层关闭回到游戏时重置实时键态边沿，防止串键误触
    virtual void OnOverlayClosed() {}

    // v1.5.0: 物资商店与主动道具生命周期钩子
    virtual void SetItemModeEnabled(bool enabled) { (void)enabled; }
    virtual bool IsItemModeEnabled() const { return false; }
    virtual bool IsAssistedRun() const { return false; }
    virtual void RefreshShopState() {}
};

} // namespace retro
