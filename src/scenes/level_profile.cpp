#include "level_profile.hpp"
#include "mission_data.hpp"

namespace th95::scene {

LevelProfile makeLevelProfile(int mission)
{
    const SceneEntry *entry = sceneEntry(mission);
    if (!entry) return {};

    LevelProfile profile;
    profile.id = entry->id;
    profile.level = entry->level;
    profile.scene = entry->scene;
    profile.world = entry->world;
    profile.enemy = entry->enemy;
    profile.ecl = entry->ecl;
    profile.bgm = entry->bgm;
    profile.requiredPhotos = missionShots(mission);
    return profile;
}

} // namespace th95::scene
