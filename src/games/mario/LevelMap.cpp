#include "LevelMap.h"
#include <iostream>

namespace retro {

bool LevelMap::IsTileSolid(TileType type) {
    switch (type) {
        case TileType::Ground:
        case TileType::Brick:
        case TileType::Question:
        case TileType::QuestionEmpty:
        case TileType::PipeTopLeft:
        case TileType::PipeTopRight:
        case TileType::PipeBodyLeft:
        case TileType::PipeBodyRight:
        case TileType::Stair:
            return true;
        default:
            return false;
    }
}

bool LevelMap::IsSolid(int col, int row) const {
    if (col < 0 || col >= cols_ || row < 0 || row >= rows_) {
        return false;
    }
    return IsTileSolid(tiles_[row * cols_ + col]);
}

TileType LevelMap::GetTile(int col, int row) const {
    if (col < 0 || col >= cols_ || row < 0 || row >= rows_) {
        return TileType::Air;
    }
    return tiles_[row * cols_ + col];
}

void LevelMap::SetTile(int col, int row, TileType type) {
    if (col >= 0 && col < cols_ && row >= 0 && row < rows_) {
        tiles_[row * cols_ + col] = type;
    }
}

RectF LevelMap::GetTileRect(int col, int row) const {
    return RectF(
        static_cast<float>(col * mario_physics::kTileSize),
        static_cast<float>(row * mario_physics::kTileSize),
        static_cast<float>(mario_physics::kTileSize),
        static_cast<float>(mario_physics::kTileSize)
    );
}

std::vector<RectF> LevelMap::GetSurroundingSolidTiles(const RectF& box) const {
    std::vector<RectF> solids;
    if (cols_ <= 0 || rows_ <= 0) return solids;

    int min_col = std::max(0, static_cast<int>(box.Left() / mario_physics::kTileSize) - 1);
    int max_col = std::min(cols_ - 1, static_cast<int>(box.Right() / mario_physics::kTileSize) + 1);
    int min_row = std::max(0, static_cast<int>(box.Top() / mario_physics::kTileSize) - 1);
    int max_row = std::min(rows_ - 1, static_cast<int>(box.Bottom() / mario_physics::kTileSize) + 1);

    for (int r = min_row; r <= max_row; ++r) {
        for (int c = min_col; c <= max_col; ++c) {
            if (IsSolid(c, r)) {
                solids.push_back(GetTileRect(c, r));
            }
        }
    }
    return solids;
}

bool LevelMap::LoadFromString(const std::vector<std::string>& ascii_map) {
    if (ascii_map.empty()) return false;

    rows_ = static_cast<int>(ascii_map.size());
    cols_ = 0;
    for (const auto& line : ascii_map) {
        if (static_cast<int>(line.size()) > cols_) {
            cols_ = static_cast<int>(line.size());
        }
    }

    tiles_.assign(rows_ * cols_, TileType::Air);
    entity_spawns_.clear();
    player_start_x_ = 24.0f;
    player_start_y_ = 65.0f;
    flagpole_x_ = static_cast<float>((cols_ - 10) * mario_physics::kTileSize);

    for (int r = 0; r < rows_; ++r) {
        const auto& line = ascii_map[r];
        for (int c = 0; c < cols_; ++c) {
            char ch = (c < static_cast<int>(line.size())) ? line[c] : ' ';
            TileType t = TileType::Air;

            switch (ch) {
                case '#': t = TileType::Ground; break;
                case 'B': t = TileType::Brick; break;
                case '?': t = TileType::Question; break;
                case '!': t = TileType::QuestionEmpty; break;
                case '[': t = TileType::PipeTopLeft; break;
                case ']': t = TileType::PipeTopRight; break;
                case '{': t = TileType::PipeBodyLeft; break;
                case '}': t = TileType::PipeBodyRight; break;
                case 'S': t = TileType::Stair; break;
                case '|':
                    t = TileType::Flagpole;
                    flagpole_x_ = static_cast<float>(c * mario_physics::kTileSize);
                    break;
                case '*':
                    t = TileType::FlagTop;
                    flagpole_x_ = static_cast<float>(c * mario_physics::kTileSize);
                    break;
                case 'C': t = TileType::Coin; break;
                case 'M':
                    // 马里奥初始出生锚点 (脚底贴合本单元格底部地平线)
                    player_start_x_ = static_cast<float>(c * mario_physics::kTileSize);
                    player_start_y_ = static_cast<float>((r + 1) * mario_physics::kTileSize - mario_physics::kMarioH);
                    t = TileType::Air;
                    break;
                case 'E':
                    // 板栗仔怪物生成点 (脚底贴合本单元格底部地平线)
                    entity_spawns_.push_back(EntitySpawn{
                        EntityType::Goomba,
                        static_cast<float>(c * mario_physics::kTileSize),
                        static_cast<float>((r + 1) * mario_physics::kTileSize - 5.0f)
                    });
                    t = TileType::Air;
                    break;
                default:
                    t = TileType::Air;
                    break;
            }
            tiles_[r * cols_ + c] = t;
        }
    }
    return true;
}

bool LevelMap::LoadDefaultLevel() {
    // 160 列 x 14 行纯文本 ASCII 世界 1-1 地图
    // 字符图元规范：
    // '#' 地面/实心基岩, 'B' 普通红砖, '?' 问号金币箱, 'S' 阶梯硬砖
    // '[]' 水管顶部, '{}' 水管身部, '|' 旗杆, '*' 旗杆球, 'E' 板栗仔, 'C' 悬浮金币, 'M' 出生点
    const std::vector<std::string> default_ascii = {
        /* R0  */ "                                                                                                                                                                ",
        /* R1  */ "                                                                                                                                            *                   ",
        /* R2  */ "                                                                                                                                            |                   ",
        /* R3  */ "                                                                                                                                            |                   ",
        /* R4  */ "                                                                                                                                            |                   ",
        /* R5  */ "                                                                                                                            S               |                   ",
        /* R6  */ "               ?   B?B?B         C C C         ?                          C C C             B?B                            SS               |                   ",
        /* R7  */ "                                                                                                                          SSS               |                   ",
        /* R8  */ "                                                         []               B?B?B                                          SSSS               |                   ",
        /* R9  */ "                                           []            {}                                     []                      SSSSS               |                   ",
        /* R10 */ "                             []            {}            {}                           []        {}                     SSSSSS               |                   ",
        /* R11 */ "    M            E           {}            {}            {}    E                 E    {}    E   {}    E               SSSSSSS     E         #                   ",
        /* R12 */ "#####################################################################  #########################################################################################",
        /* R13 */ "#####################################################################  #########################################################################################"
    };

    return LoadFromString(default_ascii);
}

} // namespace retro
