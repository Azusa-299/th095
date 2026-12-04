#include "MissionHost.hpp"
#include "scenes/level.hpp"
#include "scenes/mission_select.hpp"
#include <memory>

namespace th95::web {
namespace {
format::ScoreProfile profile;
uint16_t missionSeed=1;
std::unique_ptr<scene::MissionSelectScene> missions;
std::unique_ptr<scene::LevelScene> level;
Archive *source;
IDirect3DDevice9 *graphics;
bool externalReplay=false;

constexpr auto scorePath="/save/scoreth095.dat";
void saveProgress(){profile.save(scorePath);}
void playTrack(const char *track){auto &audio=nativeTitle()->audio();if(audio.load(*source,"/save/thbgm.dat",track))audio.start();}
int enterLevel(const scene::SceneEntry *entry) {
    if (!entry) return -1;
    auto next=std::make_unique<scene::LevelScene>();
    next->setLiveSeed(missionSeed);
    if (!next->load(*source,graphics,entry->id,&nativeTitle()->audio(),&profile,{},"/save",&nativeTitle()->config())) return -1;
    missions->selectMission(entry->id);
    profile.setSavedSelection(entry->level,entry->scene);
    saveProgress();
    level=std::move(next);
    playTrack(entry->bgm);
    return level->update({})==scene::LevelScene::Result::Running ? 2 : -1;
}
}

bool startMissions(Archive &archive, IDirect3DDevice9 &device,uint16_t seed) {
    auto next = std::make_unique<scene::MissionSelectScene>();
    next->setAssetDirectory("/save");
    if (!next->load(archive,&device,&nativeTitle()->audio(),&profile)) return false;
    const bool returning=bool(level);
    level.reset(); missions=std::move(next); source=&archive; graphics=&device; missionSeed=seed;
    if(returning)playTrack(nullptr);
    return true;
}
bool startReplay(Archive &archive,IDirect3DDevice9 &device,const std::filesystem::path &path,const std::string &demo){
    auto next=std::make_unique<scene::LevelScene>();
    if(!next->load(archive,&device,0,&nativeTitle()->audio(),nullptr,path,"/save",&nativeTitle()->config(),demo))return false;
    source=&archive;graphics=&device;externalReplay=!path.empty();missions.reset();level=std::move(next);playTrack(level->bgmName());return true;
}
void stopMissions() {
    if(missions){profile.setSavedSelection(missions->group(),missions->missionIndex());saveProgress();}
    level.reset();missions.reset();source=nullptr;graphics=nullptr;externalReplay=false;
}
bool drawMissions() {
    if (!missions&&!level) return false;
    glViewport(0,0,640,480); glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT);
    if (level) level->render(graphics,[&](auto *device,int layer){if(missions)missions->renderOverlayLayer(device,layer);else nativeTitle()->renderReplayEntranceLayer(device,layer);});
    else missions->render(graphics);
    return true;
}
extern "C" int th95_mission_selected() { return level ? level->mission() : missions ? missions->selected() : -1; }
extern "C" void th95_reset_profile() { profile={}; }
extern "C" int th95_load_profile(){format::ScoreProfile restored;if(!restored.load(scorePath))return 0;profile=std::move(restored);return 1;}
extern "C" float th95_preview_x() { return level ? level->simulation().playerX : 0; }
extern "C" unsigned th95_level_status() {
    if(!level)return 0;
    const auto &simulation=level->simulation();
    return unsigned(simulation.photos) | (unsigned(simulation.charge*100)<<8) | (unsigned(simulation.cameraState)<<16) |
        (unsigned(level->photoPixelsReady())<<20) | (unsigned(level->showingSuccess())<<21) |
        (unsigned(level->showingFailure())<<22) | (unsigned(level->showingPause())<<23) |
        (unsigned(simulation.requiredPhotos)<<24);
}
extern "C" int th95_mission_tick(unsigned pressed, unsigned held, unsigned repeated) {
    platform::InputState input;
    input.up=pressed&1; input.down=pressed&2; input.left=pressed&4; input.right=pressed&8;
    input.confirm=pressed&16; input.cancel=pressed&32;
    input.upRepeat=repeated&1; input.downRepeat=repeated&2;
    input.upHeld=held&1; input.downHeld=held&2; input.leftHeld=held&4; input.rightHeld=held&8;
    input.shiftHeld=held&64; input.skipHeld=held&128; input.showRate=pressed&256; input.lockBest=pressed&512;
    if (!missions&&!level) return -1;
    if (level) {
        if(missions&&missions->overlayActive())missions->update({});
        if(!missions)nativeTitle()->update(1.0/60,{});
        input.pause=pressed&1024;input.shiftHeld=input.shiftHeld||(held&2048);
        input.shoot=pressed&4096;input.shootHeld=held&4096;
        input.confirm=input.confirm||input.shoot;
        input.leftRepeat=repeated&4;input.rightRepeat=repeated&8;
        using Result=scene::LevelScene::Result;
        const bool outcome=level->showingSuccess()||level->showingFailure();
        const auto result=level->update(input);
        if(missions&&!outcome&&(level->showingSuccess()||level->showingFailure()))saveProgress();
        switch(result){
        case Result::Running:return 2;
        case Result::Failed:return -1;
        case Result::ReturnToTitle:
            if(externalReplay){playTrack(nullptr);stopMissions();if(nativeTitle()->openReplayBrowser())return 6;}
            return 0;
        case Result::ReturnToMissionSelect:saveProgress();return startMissions(*source,*graphics,missionSeed)?4:-1;
        case Result::StartNextMission:{
            const auto *current=scene::sceneEntry(level->mission());
            if(!current)return -1;
            const auto *next=scene::sceneEntryAt(current->level,current->scene+1);
            if(!next)next=scene::sceneEntryAt(current->level+1,0);
            saveProgress();if(next)return enterLevel(next);
            return startMissions(*source,*graphics,missionSeed)?5:-1;
        }
        }
    }
    const bool locked=input.confirm&&missions->acceptsInput()&&!missions->groupUnlocked();
    using Result = scene::MissionSelectScene::Result;
    switch (missions->update(input)) {
    case Result::Failed: return -1;
    case Result::ReturnToTitle: return missions->loaded() ? 4 : 0;
    case Result::StartMission:return enterLevel(scene::sceneEntry(missions->selected()));
    default: return locked ? 3 : missions->acceptsInput() ? 1 : 4;
    }
}
}
