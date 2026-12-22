#pragma once

#include <algorithm>
#include <cmath>

namespace retro {

// 2D 浮点矩形包围盒 (AABB - Axis-Aligned Bounding Box)
struct RectF {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    constexpr RectF() = default;
    constexpr RectF(float px, float py, float pw, float ph)
        : x(px), y(py), w(pw), h(ph) {}

    float Left() const { return x; }
    float Right() const { return x + w; }
    float Top() const { return y; }
    float Bottom() const { return y + h; }

    bool Intersects(const RectF& other) const {
        return Left() < other.Right() && Right() > other.Left() &&
               Top() < other.Bottom() && Bottom() > other.Top();
    }

    bool Contains(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

namespace mario_physics {
    // 像素马里奥物理与动力学校准常数 (8x8 图块 + 8x10 马里奥精灵 / 7x10 判定盒 + 高摩擦紧凑手感)
    inline constexpr int kTileSize = 8;                  // 单个图块像素宽高 (8x8 像素网格，120 列约展示 15 格宽，接近 FC 原版 16 格比例)
    inline constexpr float kMarioW = 7.0f;               // 马里奥碰撞盒宽度 (7 像素，比 8 像素图块略窄，穿缝顺滑不卡角)
    inline constexpr float kMarioH = 10.0f;              // 马里奥碰撞盒高度 (10 像素，1.25 格高)
    inline constexpr int kMarioSpriteW = 8;              // 马里奥视觉建模宽度 (8x10 精细像素)
    inline constexpr int kMarioSpriteH = 10;             // 马里奥视觉建模高度
    inline constexpr float kGoombaW = 8.0f;              // 板栗仔碰撞盒宽度 (8 像素)
    inline constexpr float kGoombaH = 7.0f;              // 板栗仔碰撞盒高度 (7 像素)
    inline constexpr float kGoombaSpeed = 24.0f;         // 板栗仔巡逻速度 (3.0 格/秒)

    // 垂直重力与可变跳跃曲线：满跳约 36.4px (~4.55 格 / ~3.64 倍身高)，轻松越过 4 格高管，告别飘浮感
    inline constexpr float kGravity = 340.0f;            // 按住跳跃键上升与下落基准重力 (px/s^2)
    inline constexpr float kJumpReleaseGravity = 680.0f; // 提前松开跳跃键上升阶段双倍重力 (px/s^2，长短跳层次分明)
    inline constexpr float kJumpImpulse = 160.0f;        // 起跳垂直初速度 (px/s)
    inline constexpr float kJumpCutoffFactor = 0.52f;    // 松开跳跃键上升速度衰减系数
    inline constexpr float kMinJumpHoldTime = 0.055f;    // 实时键态最小上升保护期 (~3 帧，防止首帧误截断)
    inline constexpr float kMaxFallSpeed = 220.0f;       // 最大下落终端速度 (px/s，配合分步防穿模)
    inline constexpr float kStompBounceNormal = 112.0f;  // 踩怪普通反弹速度
    inline constexpr float kStompBounceHigh = 152.0f;    // 踩怪按住跳跃高反弹速度

    // 水平运动与高摩擦紧凑急停标定
    inline constexpr float kMaxWalkSpeed = 68.0f;        // 正常行走最大水平速度 (8.5 格/秒)
    inline constexpr float kMaxSprintSpeed = 100.0f;     // 疾跑最大水平速度 (12.5 格/秒)
    inline constexpr float kRunAccel = 420.0f;           // 地面水平加速度 (px/s^2)
    inline constexpr float kAirAccel = 300.0f;           // 空中水平转向加速度 (px/s^2)
    inline constexpr float kFriction = 720.0f;           // 高地面摩擦系数 (px/s^2：满走停距 ~0.4 格，满冲停距 ~0.87 格)
    inline constexpr float kTurnDecel = 1200.0f;         // 反向按方向键急刹牵引力 (px/s^2，迅速刹停绝不打滑)
    inline constexpr float kAirFriction = 110.0f;        // 空中水平阻尼 (px/s^2，保跳坑弧线又不过度漂移)
    inline constexpr float kTapStartSpeed = 28.0f;       // 地面静止起步静摩擦克服初速 (px/s，保证轻点即刻可见位移)
    inline constexpr float kMicroTapSpeed = 64.0f;       // 超短帧内轻点微移单帧脉冲突速 (~2.3px = 0.29 格即刹停)
    inline constexpr float kPosixTapHoldSec = 0.085f;    // POSIX 无实时键态终端单次按键保持窗口 (收紧防滑行)

    // 平台手感辅助与防卡角标定
    inline constexpr float kCoyoteTime = 0.11f;          // 土狼时间 (~6-7 帧)
    inline constexpr float kJumpBufferTime = 0.13f;      // 预输入跳跃缓冲 (~7-8 帧)
    inline constexpr float kLedgeStepAssist = 2.5f;      // 台阶上沿防卡角吸附深度 (px，吸附前严格校验头顶无实心障碍)
    inline constexpr float kCeilingCornerNudge = 2.2f;   // 顶头单侧擦角滑入容错深度 (px，滑入前严格校验侧向无实心障碍)
    inline constexpr float kMaxPhysicsSubStep = 0.02f;   // 物理子步长上限 (防低帧率穿墙/穿怪)

    // 顶部 HUD 与横竖双向镜头常数
    inline constexpr int kHudHeightPx = 5;               // 顶部 2 终端行 + 1px 底边线
    inline constexpr float kCameraRightAnchorRatio = 0.42f;  // 向右推进死区右缘
    inline constexpr float kCameraLeftAnchorRatio = 0.26f;   // 向左弹性回拉死区左缘
    inline constexpr float kCameraBacktrackBase = 32.0f;     // 基础最小回退距离 (4 格)
    inline constexpr float kCameraBacktrackSlope = 0.22f;    // 向前推进增加回退预算比例
    inline constexpr float kCameraBacktrackCapRatio = 0.90f; // 回退上限比例 (下限 128px)
    inline constexpr float kCameraTopAnchorRatio = 0.28f;    // 垂直镜头上推触发线
    inline constexpr float kCameraBottomAnchorRatio = 0.72f; // 垂直镜头回落触发线

    // 经典分级计分常数 (杜绝刷分)
    inline constexpr int kScoreBrickCrack = 30;          // 普通砖第 1 击裂纹 (+30)
    inline constexpr int kScoreBrickBreak = 20;          // 普通砖第 2 击击碎 (+20，单砖封顶 50)
    inline constexpr int kScoreCoin = 200;               // 问号箱 / 悬浮金币 (+200)
    inline constexpr int kScoreTimePerSec = 50;          // 通关剩余时间每秒折算 (+50)
    inline constexpr int kScoreStageClearBonus = 1000;   // 通关城堡大奖 (+1000)
}

} // namespace retro
