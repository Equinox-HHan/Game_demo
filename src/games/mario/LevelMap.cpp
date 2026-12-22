#include "LevelMap.h"
#include <cmath>

namespace retro {

bool LevelMap::IsTileSolid(TileType type) {
    switch (type) {
        case TileType::Ground:
        case TileType::Brick:
        case TileType::BrickCracked:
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

    const float ts = static_cast<float>(mario_physics::kTileSize);
    int min_col = std::max(0, static_cast<int>(std::floor(box.Left() / ts)) - 1);
    int max_col = std::min(cols_ - 1, static_cast<int>(std::floor(box.Right() / ts)) + 1);
    int min_row = std::max(0, static_cast<int>(std::floor(box.Top() / ts)) - 1);
    int max_row = std::min(rows_ - 1, static_cast<int>(std::floor(box.Bottom() / ts)) + 1);

    for (int r = min_row; r <= max_row; ++r) {
        for (int c = min_col; c <= max_col; ++c) {
            if (IsSolid(c, r)) {
                solids.push_back(GetTileRect(c, r));
            }
        }
    }
    return solids;
}

bool LevelMap::IntersectsAnySolid(const RectF& box) const {
    if (cols_ <= 0 || rows_ <= 0) return false;
    const float ts = static_cast<float>(mario_physics::kTileSize);
    int min_col = std::max(0, static_cast<int>(std::floor(box.Left() / ts)));
    int max_col = std::min(cols_ - 1, static_cast<int>(std::floor((box.Right() - 0.001f) / ts)));
    int min_row = std::max(0, static_cast<int>(std::floor(box.Top() / ts)));
    int max_row = std::min(rows_ - 1, static_cast<int>(std::floor((box.Bottom() - 0.001f) / ts)));

    for (int r = min_row; r <= max_row; ++r) {
        for (int c = min_col; c <= max_col; ++c) {
            if (IsSolid(c, r) && box.Intersects(GetTileRect(c, r))) {
                return true;
            }
        }
    }
    return false;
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

    const float ts = static_cast<float>(mario_physics::kTileSize);
    tiles_.assign(rows_ * cols_, TileType::Air);
    entity_spawns_.clear();
    ground_row_ = std::max(1, rows_ - 2);
    ground_top_y_ = static_cast<float>(ground_row_) * ts;
    player_start_x_ = 4.0f * ts;
    player_start_y_ = ground_top_y_ - mario_physics::kMarioH;

    int pole_col = std::max(0, cols_ - 10);
    int pole_top_row = 1;
    int pole_bottom_row = std::max(1, ground_row_ - 2);
    bool found_pole = false;

    for (int r = 0; r < rows_; ++r) {
        const auto& line = ascii_map[r];
        for (int c = 0; c < cols_; ++c) {
            char ch = (c < static_cast<int>(line.size())) ? line[c] : ' ';
            TileType t = TileType::Air;

            switch (ch) {
                case '#': t = TileType::Ground; break;
                case 'B': t = TileType::Brick; break;
                case 'b': t = TileType::BrickCracked; break;
                case '?': t = TileType::Question; break;
                case '!': t = TileType::QuestionEmpty; break;
                case '[': t = TileType::PipeTopLeft; break;
                case ']': t = TileType::PipeTopRight; break;
                case '{': t = TileType::PipeBodyLeft; break;
                case '}': t = TileType::PipeBodyRight; break;
                case 'S': t = TileType::Stair; break;
                case '|':
                    t = TileType::Flagpole;
                    if (!found_pole) {
                        pole_col = c;
                        pole_top_row = r;
                        pole_bottom_row = r;
                        found_pole = true;
                    } else if (c == pole_col) {
                        pole_top_row = std::min(pole_top_row, r);
                        pole_bottom_row = std::max(pole_bottom_row, r);
                    }
                    break;
                case '*':
                    t = TileType::FlagTop;
                    if (!found_pole) {
                        pole_col = c;
                        pole_top_row = r;
                        pole_bottom_row = r;
                        found_pole = true;
                    } else if (c == pole_col) {
                        pole_top_row = std::min(pole_top_row, r);
                    }
                    break;
                case 'C': t = TileType::Coin; break;
                case 'M':
                    // 马里奥初始出生锚点 (脚底贴合本单元格底部地平线)
                    player_start_x_ = static_cast<float>(c) * ts;
                    player_start_y_ = static_cast<float>(r + 1) * ts - mario_physics::kMarioH;
                    t = TileType::Air;
                    break;
                case 'E':
                    // 板栗仔怪物生成点 (脚底贴合本单元格底部地平线)
                    entity_spawns_.push_back(EntitySpawn{
                        EntityType::Goomba,
                        static_cast<float>(c) * ts,
                        static_cast<float>(r + 1) * ts - mario_physics::kGoombaH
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

    // 动态推算地平线与旗杆顶/底座真实像素锚点，彻底杜绝硬编码像素假设
    for (int r = rows_ - 1; r >= 0; --r) {
        if (GetTile(0, r) == TileType::Ground) {
            ground_row_ = r;
        }
    }
    ground_top_y_ = static_cast<float>(ground_row_) * ts;

    flagpole_x_ = static_cast<float>(pole_col) * ts;
    flagpole_top_y_ = static_cast<float>(pole_top_row) * ts;
    int base_row = pole_bottom_row + 1;
    while (base_row < rows_ && !IsSolid(pole_col, base_row)) {
        base_row++;
    }
    if (base_row >= rows_) base_row = ground_row_;
    flagpole_base_y_ = static_cast<float>(base_row) * ts;

    int castle_col = std::min(cols_ - 6, pole_col + 10);
    castle_door_x_ = static_cast<float>(castle_col) * ts;
    return true;
}

bool LevelMap::LoadDefaultLevel() {
    // 160 列 x 14 行经典 Super Mario Bros World 1-1 校准布局 (8x8 像素格):
    // - 前中段主砖行校准至 R8 (距地 R12 恰好 3 格空隙，轻中跳即顺手敲砖)
    // - 保留经典 R4 高空问号箱 (col 21) 与 R5/R7 金币弧线，踩上 R8 砖块即可探顶
    // - 终点 7 级台阶 (col 122..129，顶台 2 格宽) 距旗杆 (col 138) 9 格：疾跑纵跃直抓旗顶 +1000！
    // - 旗杆右侧留足 21 格空间绘制终点像素城堡 (门心 col 148)
    const std::vector<std::string> default_ascii = {
        /* R0  */ "                                                                                                                                                                ",
        /* R1  */ "                                                                                                                                          *                     ",
        /* R2  */ "                                                                                                                                          |                     ",
        /* R3  */ "                                                                                                                                          |                     ",
        /* R4  */ "                     ?                                                                                                                    |                     ",
        /* R5  */ "                                                                          C C C                            C C                  SS        |                     ",
        /* R6  */ "                                                                                                                               SSS        |                     ",
        /* R7  */ "                                 C C C                                                                                        SSSS        |                     ",
        /* R8  */ "               ?   B?B?B                         ?       []               B?B?B            B?B            BB?BB              SSSSS        |                     ",
        /* R9  */ "                                           []            {}                                     []                          SSSSSS        |                     ",
        /* R10 */ "                             []            {}            {}                           []        {}                         SSSSSSS        |                     ",
        /* R11 */ "    M            E           {}            {}            {}    E                 E    {}    E   {}    E            E      SSSSSSSS        #                     ",
        /* R12 */ "#####################################################################  #########################################################################################",
        /* R13 */ "#####################################################################  #########################################################################################"
    };

    return LoadFromString(default_ascii);
}

} // namespace retro
