#pragma once

#include "engine/Color.h"
#include <array>
#include <vector>

namespace retro {

enum class TetrominoType {
    None = 0,
    I = 1,
    J = 2,
    L = 3,
    O = 4,
    S = 5,
    T = 6,
    Z = 7
};

struct BlockOffset {
    int x = 0;
    int y = 0;
};

// 7 种经典俄罗斯方块在 4 个朝向 (0:默认, 1:顺时针90°, 2:180°, 3:逆时针270°) 下的标准 SRS 相对坐标
class TetrominoData {
public:
    static const std::array<BlockOffset, 4>& GetBlocks(TetrominoType type, int rotation) {
        int r = (rotation % 4 + 4) % 4;
        int t = static_cast<int>(type);
        if (t < 1 || t > 7) {
            static const std::array<BlockOffset, 4> empty{};
            return empty;
        }
        return kShapes[t - 1][r];
    }

    static Pixel GetColor(TetrominoType type) {
        switch (type) {
            case TetrominoType::I: return Pixel{0, 225, 245};   // 炫酷青蓝 (Cyan)
            case TetrominoType::J: return Pixel{45, 95, 235};   // 经典宝石蓝 (Royal Blue)
            case TetrominoType::L: return Pixel{245, 135, 20};  // 活力暖橙 (Orange)
            case TetrominoType::O: return Pixel{245, 215, 25};  // 金灿亮黄 (Yellow)
            case TetrominoType::S: return Pixel{45, 220, 50};   // 荧光青翠 (Green)
            case TetrominoType::T: return Pixel{185, 45, 225};  // 霓虹紫罗兰 (Purple)
            case TetrominoType::Z: return Pixel{235, 45, 45};   // 烈焰绯红 (Red)
            default: return colors::LightGray;
        }
    }

    // 标准 SRS 踢墙偏移表 (Wall Kick Data)
    // 屏幕坐标系下: +x 向右, +y 向下
    static const std::vector<BlockOffset>& GetWallKicks(TetrominoType type, int from_rot, int to_rot) {
        int f = (from_rot % 4 + 4) % 4;
        int t = (to_rot % 4 + 4) % 4;

        if (type == TetrominoType::O) {
            static const std::vector<BlockOffset> o_kicks = {{0, 0}};
            return o_kicks;
        }

        if (type == TetrominoType::I) {
            return GetIKicks(f, t);
        }

        return GetJLSTZKicks(f, t);
    }

private:
    // kShapes[type_idx][rotation][block_idx]
    static inline const std::array<BlockOffset, 4> kShapes[7][4] = {
        // 1. I (4x4 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{3, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{2, 0}, BlockOffset{2, 1}, BlockOffset{2, 2}, BlockOffset{2, 3}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{0, 2}, BlockOffset{1, 2}, BlockOffset{2, 2}, BlockOffset{3, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{1, 2}, BlockOffset{1, 3}}
        },
        // 2. J (3x3 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{0, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{1, 2}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{2, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{0, 2}, BlockOffset{1, 2}}
        },
        // 3. L (3x3 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{2, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{1, 2}, BlockOffset{2, 2}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{0, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{0, 0}, BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{1, 2}}
        },
        // 4. O (2x2 空间)
        {
            // Rot 0..3 (对称不旋转)
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}}
        },
        // 5. S (3x3 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{2, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{2, 2}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{0, 2}, BlockOffset{1, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{0, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{1, 2}}
        },
        // 6. T (3x3 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{1, 2}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{1, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{1, 2}}
        },
        // 7. Z (3x3 空间)
        {
            // Rot 0
            std::array<BlockOffset, 4>{BlockOffset{0, 0}, BlockOffset{1, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}},
            // Rot 1
            std::array<BlockOffset, 4>{BlockOffset{2, 0}, BlockOffset{1, 1}, BlockOffset{2, 1}, BlockOffset{1, 2}},
            // Rot 2
            std::array<BlockOffset, 4>{BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{1, 2}, BlockOffset{2, 2}},
            // Rot 3
            std::array<BlockOffset, 4>{BlockOffset{1, 0}, BlockOffset{0, 1}, BlockOffset{1, 1}, BlockOffset{0, 2}}
        }
    };

    static const std::vector<BlockOffset>& GetJLSTZKicks(int from, int to) {
        static const std::vector<BlockOffset> kicks_0_1 = {{0, 0}, {-1, 0}, {-1, -1}, {0, 2}, {-1, 2}};
        static const std::vector<BlockOffset> kicks_1_0 = {{0, 0}, {1, 0}, {1, 1}, {0, -2}, {1, -2}};
        static const std::vector<BlockOffset> kicks_1_2 = {{0, 0}, {1, 0}, {1, 1}, {0, -2}, {1, -2}};
        static const std::vector<BlockOffset> kicks_2_1 = {{0, 0}, {-1, 0}, {-1, -1}, {0, 2}, {-1, 2}};
        static const std::vector<BlockOffset> kicks_2_3 = {{0, 0}, {1, 0}, {1, -1}, {0, 2}, {1, 2}};
        static const std::vector<BlockOffset> kicks_3_2 = {{0, 0}, {-1, 0}, {-1, 1}, {0, -2}, {-1, -2}};
        static const std::vector<BlockOffset> kicks_3_0 = {{0, 0}, {-1, 0}, {-1, 1}, {0, -2}, {-1, -2}};
        static const std::vector<BlockOffset> kicks_0_3 = {{0, 0}, {1, 0}, {1, -1}, {0, 2}, {1, 2}};
        static const std::vector<BlockOffset> fallback  = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}};

        if (from == 0 && to == 1) return kicks_0_1;
        if (from == 1 && to == 0) return kicks_1_0;
        if (from == 1 && to == 2) return kicks_1_2;
        if (from == 2 && to == 1) return kicks_2_1;
        if (from == 2 && to == 3) return kicks_2_3;
        if (from == 3 && to == 2) return kicks_3_2;
        if (from == 3 && to == 0) return kicks_3_0;
        if (from == 0 && to == 3) return kicks_0_3;
        return fallback;
    }

    static const std::vector<BlockOffset>& GetIKicks(int from, int to) {
        static const std::vector<BlockOffset> kicks_0_1 = {{0, 0}, {-2, 0}, {1, 0}, {-2, 1}, {1, -2}};
        static const std::vector<BlockOffset> kicks_1_0 = {{0, 0}, {2, 0}, {-1, 0}, {2, -1}, {-1, 2}};
        static const std::vector<BlockOffset> kicks_1_2 = {{0, 0}, {-1, 0}, {2, 0}, {-1, -2}, {2, 1}};
        static const std::vector<BlockOffset> kicks_2_1 = {{0, 0}, {1, 0}, {-2, 0}, {1, 2}, {-2, -1}};
        static const std::vector<BlockOffset> kicks_2_3 = {{0, 0}, {2, 0}, {-1, 0}, {2, -1}, {-1, 2}};
        static const std::vector<BlockOffset> kicks_3_2 = {{0, 0}, {-2, 0}, {1, 0}, {-2, 1}, {1, -2}};
        static const std::vector<BlockOffset> kicks_3_0 = {{0, 0}, {1, 0}, {-2, 0}, {1, 2}, {-2, -1}};
        static const std::vector<BlockOffset> kicks_0_3 = {{0, 0}, {-1, 0}, {2, 0}, {-1, -2}, {2, 1}};
        static const std::vector<BlockOffset> fallback  = {{0, 0}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}};

        if (from == 0 && to == 1) return kicks_0_1;
        if (from == 1 && to == 0) return kicks_1_0;
        if (from == 1 && to == 2) return kicks_1_2;
        if (from == 2 && to == 1) return kicks_2_1;
        if (from == 2 && to == 3) return kicks_2_3;
        if (from == 3 && to == 2) return kicks_3_2;
        if (from == 3 && to == 0) return kicks_3_0;
        if (from == 0 && to == 3) return kicks_0_3;
        return fallback;
    }
};

} // namespace retro
