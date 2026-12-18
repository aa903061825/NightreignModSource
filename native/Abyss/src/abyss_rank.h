// Rank artwork and nine-tier presentation retained from the authorized author.
// The accumulator is uint64_t; 99999 unlocks the walker artwork, not a storage cap.
#pragma once
#include <algorithm>
#include <cstdint>
#include "abyss_tuning.h"
namespace abyss_rank {
inline constexpr int kLevels=9,kWalkerTier=9,kPointsPerLevel=10000,kMaxPoints=99999;
inline int Level(uint64_t points){return int(std::min<uint64_t>(points/kPointsPerLevel,kLevels-1));}
inline int LevelFloor(int level){return std::clamp(level,0,kLevels-1)*kPointsPerLevel;}
inline int LevelCeil(int level){return level>=kLevels-1?kMaxPoints:LevelFloor(level)+kPointsPerLevel;}
inline bool ReachesWalker(uint64_t points){return points>=kMaxPoints;}
inline int Tier(uint64_t points,bool walker=false){return walker||ReachesWalker(points)?kWalkerTier:Level(points);}
inline const char* LevelNumeral(int level){static const char* const names[]={"Ⅰ","Ⅱ","Ⅲ","Ⅳ","Ⅴ","Ⅵ","Ⅶ","Ⅷ","Ⅸ"};return names[std::clamp(level,0,8)];}
inline uint64_t VictoryPoints(const abyss::Layers& layers){return abyss::WinPoints(layers);}
inline uint64_t DefeatPoints(){return 0;}
} // namespace abyss_rank
