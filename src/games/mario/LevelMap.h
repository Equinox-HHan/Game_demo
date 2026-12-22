#pragma once

#include "Physics.h"
#include <vector>
#include <string>
#include <cstdint>

namespace retro {

// 关卡图块类型枚举
enum class TileType : uint8_t {
    Air = 0,
    Ground,          // '#' 地面/实心基岩
    Brick,           // 'B' 完好普通红砖 (第 1 击裂纹 +30)
    BrickCracked,    // 'b' 裂纹红砖 (第 2 击击碎消失 +20，单砖严格封顶 50 分)
    Question,        // '?' 问号箱 (未开启，首次顶出金币 +200)
    QuestionEmpty,   // '!' 已顶开的空白铁箱 (不可再弹跳加分)
    PipeTopLeft,     // '[' 水管顶端左半
    PipeTopRight,    // ']' 水管顶端右半
    PipeBodyLeft,    // '{' 水管柱身左半
    PipeBodyRight,   // '}' 水管柱身右半
    Stair,           // 'S' 终点阶梯硬方块
    Flagpole,        // '|' 旗杆 (非固体，触发通关)
    FlagTop,         // '*' 旗杆顶端金球
    Coin,            // 'C' 悬浮金币 (非固体，拾取加分)
};

// 实体生成点类型
enum class EntityType {
    Goomba,          // 'E' 板栗仔巡逻怪
};

struct EntitySpawn {
    EntityType type;
    float pixel_x;
    float pixel_y;
};

class LevelMap {
public:
    LevelMap() = default;

    // 解析 ASCII 纯文本关卡字符矩阵
    bool LoadFromString(const std::vector<std::string>& ascii_map);

    // 加载经典 Super Mario Bros World 1-1 复古复刻关卡 (160 宽 x 14 高，8x8 像素格)
    bool LoadDefaultLevel();

    // 尺寸信息
    int GetCols() const { return cols_; }
    int GetRows() const { return rows_; }
    int GetWidthPixels() const { return cols_ * mario_physics::kTileSize; }
    int GetHeightPixels() const { return rows_ * mario_physics::kTileSize; }

    // 图块查询与修改
    TileType GetTile(int col, int row) const;
    void SetTile(int col, int row, TileType type);
    bool IsSolid(int col, int row) const;
    static bool IsTileSolid(TileType type);

    // 碰撞几何查询
    RectF GetTileRect(int col, int row) const;
    std::vector<RectF> GetSurroundingSolidTiles(const RectF& box) const;
    bool IntersectsAnySolid(const RectF& box) const;

    // 实体与关键锚点
    const std::vector<EntitySpawn>& GetEntitySpawns() const { return entity_spawns_; }
    float GetPlayerStartX() const { return player_start_x_; }
    float GetPlayerStartY() const { return player_start_y_; }
    float GetFlagpoleX() const { return flagpole_x_; }
    float GetFlagpoleTopY() const { return flagpole_top_y_; }
    float GetFlagpoleBaseY() const { return flagpole_base_y_; }
    float GetGroundTopY() const { return ground_top_y_; }
    int GetGroundRow() const { return ground_row_; }
    float GetCastleDoorX() const { return castle_door_x_; }

private:
    int cols_ = 0;
    int rows_ = 0;
    std::vector<TileType> tiles_;
    std::vector<EntitySpawn> entity_spawns_;

    float player_start_x_ = 4.0f * mario_physics::kTileSize;
    float player_start_y_ = 12.0f * mario_physics::kTileSize - mario_physics::kMarioH;
    float flagpole_x_ = 138.0f * mario_physics::kTileSize;
    float flagpole_top_y_ = 1.0f * mario_physics::kTileSize;
    float flagpole_base_y_ = 11.0f * mario_physics::kTileSize;
    float ground_top_y_ = 12.0f * mario_physics::kTileSize;
    int ground_row_ = 12;
    float castle_door_x_ = 148.0f * mario_physics::kTileSize;
};

} // namespace retro
