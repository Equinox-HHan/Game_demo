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
    // 像素马里奥物理与动力学校准常数 (针对 60 FPS 终端画布手感与障碍物越障标定)
    inline constexpr float kGravity = 250.0f;          // 重力加速度 (px/s^2, 按住跳跃键上升与下落基准重力)
    inline constexpr float kJumpReleaseGravity = 460.0f; // 松开跳跃键后上升阶段加强重力 (px/s^2, 令短按/长按高度层次分明)
    inline constexpr float kRunAccel = 260.0f;         // 跑动水平加速度 (px/s^2, 响应灵敏迅捷)
    inline constexpr float kMaxWalkSpeed = 54.0f;      // 正常行走最大水平速度 (px/s)
    inline constexpr float kMaxSprintSpeed = 82.0f;    // 冲刺/疾跑最大水平速度 (px/s)
    inline constexpr float kFriction = 260.0f;         // 地面滑动阻尼摩擦力 (px/s^2, 紧凑刹车手感)
    inline constexpr float kAirFriction = 30.0f;       // 空中水平阻尼 (px/s^2, 保持腾空惯性冲量)
    inline constexpr float kJumpImpulse = 130.0f;      // 起跳垂直初速度 (px/s, 顶点跃升达 33.8 像素，超 5 个网格高度)
    inline constexpr float kJumpCutoffFactor = 0.5f;   // 提前松开跳跃键速度衰减系数 (50% 动态截断)
    inline constexpr float kMaxFallSpeed = 160.0f;     // 最大下落终端速度 (px/s)
    inline constexpr int kTileSize = 6;                // 单个图块像素宽高 (6x6 像素网格)
    inline constexpr float kMarioW = 5.0f;             // 马里奥碰撞盒宽度 (5 像素)
    inline constexpr float kMarioH = 7.0f;             // 马里奥碰撞盒高度 (7 像素)
    inline constexpr float kCoyoteTime = 0.12f;        // 土狼时间 (离台滞空可跳跃缓冲期，约 7 帧)
    inline constexpr float kJumpBufferTime = 0.14f;    // 预输入跳跃缓冲期 (着陆前约 8 帧输入记忆)
    inline constexpr float kLedgeStepAssist = 2.2f;    // 边缘斜向圆滑防卡角吸附深度 (px)
}

} // namespace retro
