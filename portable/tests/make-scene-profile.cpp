#include "formats/score.hpp"
#include <iostream>

int main() {
    th95::format::ScoreProfile profile;
    for(int group=0;group<12;++group){
        const int mission=group*10;
        profile.createRecord(mission);
        profile.setField(mission,68,10000);
    }
    for(auto byte:profile.serialize())std::cout<<"0123456789abcdef"[byte>>4]<<"0123456789abcdef"[byte&15];
}
