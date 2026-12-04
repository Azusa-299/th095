#pragma once
#include "archive.hpp"
#include "platform/gfx.hpp"
#include "scenes/title.hpp"
namespace th95::web {
bool startMissions(Archive &archive, IDirect3DDevice9 &device,uint16_t seed);
bool drawMissions();
scene::TitleScene *nativeTitle();
bool startReplay(Archive&,IDirect3DDevice9&,const std::filesystem::path&,const std::string&);
void stopMissions();
}
