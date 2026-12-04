#include "TitleHost.hpp"
#include "MissionHost.hpp"
#include "formats/anm.hpp"
#include <SDL3/SDL.h>
#include <memory>

namespace th95::web {
namespace {
SDL_Window *window;
SDL_GLContext context;
IDirect3DDevice9 device;
std::unique_ptr<scene::TitleScene> title;
Archive *activeArchive;
}

scene::TitleScene *nativeTitle(){return title.get();}
int startTitle(Archive &archive) {
    stopMissions(); activeArchive=&archive;
    title.reset();
    if (!window) {
        SDL_SetHint(SDL_HINT_EMSCRIPTEN_CANVAS_SELECTOR,"#title-screen");
        SDL_SetHint(SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT,"#none");
        if (!SDL_Init(SDL_INIT_VIDEO)) return -1;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,0);
        window=SDL_CreateWindow("TH095",640,480,SDL_WINDOW_OPENGL);
        if (window) context=SDL_GL_CreateContext(window);
        if (!context || !device.init()) {
            if (context) SDL_GL_DestroyContext(context);
            if (window) SDL_DestroyWindow(window);
            context=nullptr; window=nullptr; SDL_Quit(); return -1;
        }
    }
    std::error_code error;std::filesystem::create_directories("/save/replay",error);
    auto next=std::make_unique<scene::TitleScene>();
    next->configure("/save/th095.cfg","/save/thbgm.dat");
    if (!next->load(archive,&device,"/save/thbgm.dat")) return -2;
    title=std::move(next);
    return 1;
}
extern "C" int th95_title_mode(){if(!title)return 0;return title->helpActive()?4:title->optionActive()?3:title->musicRoomActive()?2:title->replayBrowserActive()?1:0;}
extern "C" unsigned th95_input_config(){
    if(!title)return 0;
    auto &config=title->config();unsigned packed=unsigned(config.displayMode()!=0)<<24;
    for(int slot=0;slot<3;++slot){const auto key=config.keyBinding(slot);if(key<32)packed|=unsigned(key)<<(slot*8);}
    return packed;
}
extern "C" int th95_title_tick(unsigned pressed,unsigned repeat,int button) {
    if (!title) return -1;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {}
    platform::InputState input;
    input.up=pressed&1;input.down=pressed&2;input.left=pressed&4;input.right=pressed&8;
    input.confirm=pressed&16;input.cancel=pressed&32;input.buttonIndex=button;
    input.upRepeat=repeat&1;input.downRepeat=repeat&2;input.leftRepeat=repeat&4;input.rightRepeat=repeat&8;
    const bool editing=title->optionActive();
    title->update(1.0/60,input);
    if(editing&&!title->optionActive())title->saveConfig();
    if(title->quitRequested())return 6;
    if(title->consumeMissionSelect())return 7;
    auto path=title->consumeReplayPath();auto demo=title->consumeDemoReplay();
    if(!path.empty()||!demo.empty())return startReplay(*activeArchive,device,path,demo)?8:9;
    return title->menuSelection();
}
extern "C" int th95_mission_start(unsigned seed) { return title && activeArchive && startMissions(*activeArchive,device,uint16_t(seed)); }
extern "C" void th95_title_draw() {
    if(!drawMissions()&&title){glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);title->render(&device);}
    if(window)SDL_GL_SwapWindow(window);
}
extern "C" void th95_title_stop() { stopMissions(); if(title)title->saveConfig();title.reset(); activeArchive=nullptr; }
}
