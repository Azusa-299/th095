#pragma once

#include "scene_table.hpp"

namespace th95::scene {

// Data owned by a mission, separated from the shared photo-game runtime.
// Resource names come from the retail scene table; gameplay systems should
// consume this object instead of branching on a particular LV number.
struct LevelProfile {
    int id = -1;
    int level = 0;
    int scene = 0;
    const char *world = nullptr;
    const char *enemy = nullptr;
    const char *ecl = nullptr;
    const char *bgm = nullptr;
    int requiredPhotos = 5;

    bool valid() const { return id >= 0 && world && enemy && ecl && bgm; }
};

// Builds the data contract used by LevelScene, LevelSimulation and future
// level-specific adapters. An invalid profile means the scene id is unknown.
LevelProfile makeLevelProfile(int mission);

} // namespace th95::scene
