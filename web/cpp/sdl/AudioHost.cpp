#include "platform/audio.hpp"
#include "platform/sound_effects.hpp"
#include <emscripten.h>
#include <cstring>

namespace th95::platform {
bool Audio::load(Archive &source,const std::filesystem::path&,const char *track){
    archive=&source;end=0;
    const auto *entry=source.find("thbgm.fmt");if(!entry)return false;
    const auto bytes=source.extract(*entry);
    if(track && std::strrchr(track,'/'))track=std::strrchr(track,'/')+1;
    for(size_t pos=0;pos+52<=bytes.size();pos+=52){
        const auto *row=bytes.data()+pos;
        if(track && std::strncmp((const char*)row,track,16))continue;
        std::memcpy(&offset,row+16,4);std::memcpy(&loop,row+24,4);std::memcpy(&end,row+28,4);
        return row[32]==1 && row[34]==2 && row[46]==16 && loop<end && end<=128*1024*1024 && !(end%4) && !(loop%4);
    }
    return false;
}
bool Audio::start(){if(!end)return false;EM_ASM({Module['sound']?.music($0>>>0,$1>>>0,$2>>>0);},offset,loop,end);return true;}
bool Audio::hasPlaybackProgress()const{return EM_ASM_INT({return Number(!!Module['sound']?.playing);});}
void Audio::setVolumes(int bgm,int se){EM_ASM({Module['sound']?.volume($0,$1);},bgm,se);}
void Audio::stopEffect(int id){EM_ASM({Module['sound']?.stopEffect($0);},id);}
void Audio::playEffect(int id,float pan){
    if(!archive||id<0||id>=int(soundEffects.size()))return;
    const auto &effect=soundEffects[id];
    if(!EM_ASM_INT({return Number(!Module['sound'] || Module['sound'].cached($0));},id)){
        const auto *entry=archive->find(effect.file);if(!entry)return;
        const auto bytes=archive->extract(*entry);
        EM_ASM({Module['sound']?.cache($0,HEAPU8.slice($1,$1+$2));},id,bytes.data(),bytes.size());
    }
    EM_ASM({Module['sound']?.effect($0,$1,$2);},id,pan,effect.volume);
}
}
