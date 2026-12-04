#include "level.hpp"
#include "level_internal.hpp"
#include "../log.hpp"
#include "../formats/mission.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include <sstream>

namespace th95::scene {
void LevelScene::ascii(IDirect3DDevice9*d,const char*text,float x,float y,DWORD tint){
    // The retail fixed advance is nine pixels; glyphs are 14.
    for(const unsigned char*p=reinterpret_cast<const unsigned char*>(text);*p;++p){m_ascii.draw(d,*p-32,x,y,tint);x+=9;}
}
void LevelScene::drawWorld(IDirect3DDevice9*d,bool aimingEffects,const EntranceLayer& entrance){
    DWORD background=0x80808080,objects=0x80808080;
    if(aimingEffects){
        // Retail only modulates the world animation while aiming (its colour
        // object is the sole owner of the 0x60xxxxxx constant); bullets,
        // enemies, the player and effects keep their normal modulation. Tinting
        // them here made every sprite a flat dark silhouette inside the frame.
        const unsigned gray=64+unsigned(64*std::clamp((.35f-m_sim.charge)/.35f,0.0f,1.0f));
        background=0x60000000|gray*0x010101;
    }
    m_world.draw(d,background);
    const RECT field{128,16,512,464};d->SetScissorRect(&field);d->SetRenderState(D3DRS_SCISSORTESTENABLE,TRUE);
    for(int layer=0;layer<=6;++layer){
        if(entrance)entrance(d,layer);
        // 0x404A30 creates script 0 then script 1 as independent ANMs. Their
        // insertion order and both texture alpha channels matter: LV4 blends
        // two differently scrolling views of the same patterned page.
        if(layer==0)for(const auto&e:m_entryEffects){
            // The declaration backdrops use the same 0x80808080 unity
            // modulation as other ANM actors. A full-white context doubles the
            // stored alpha (255*a/128), so the dim label-2 state (alpha 32)
            // painted a visible red wash where retail keeps the rows muted.
            const DWORD emod=aimingEffects?background:0x80808080u;
            if(e.rows[0].alive())e.rows[0].drawLegacyRaster(d,emod);
            if(e.rows[1].alive())e.rows[1].drawLegacyRaster(d,emod);
        }
        // Retail's depth mask protects the frame before later world layers
        // are drawn. With scissors, composite the outside filter after the
        // declaration backdrops, so those backdrops cannot paint over it.
        if(layer==0&&aimingEffects){drawAimOutside(d);d->SetScissorRect(&field);}
        // Retail draws enemies at priority 10 and the player at 11, both
        // before the bullet task. Keep actors ahead of world overlays but
        // behind every bullet layer, rather than tying them to ANM layer 3.
        if(layer==0){
            if(!m_sim.dead)m_playerVisual.drawLegacyRaster(d);
            for(const auto&e:m_sim.enemies())if(!e.hidden)
                for(const auto&visual:e.visuals)if(visual.alive())visual.drawLegacyRaster(d);
        }
        for(const auto&e:m_sim.independentAnimations())
            if(e.animation.layer()==layer)e.animation.drawLegacyRaster(d);
        for(const auto&b:m_sim.bullets())if(bulletLayers[std::clamp(b.type,0,23)]==layer)b.animation.drawLegacyRaster(d);
        for(const auto&laser:m_sim.lasers())if(laser.body.layer()==layer){
            laser.body.drawLegacyRaster(d);
            if(laser.tailOffset==0.0f)laser.tail.drawLegacyRaster(d);
        }
        if(layer==6){
            m_hitpoint.draw(d,objects);
            // Retail registers the ascii brush before the text strip, so it
            // sits behind the name. 0x4089F0 dims both from the player's Y.
            const unsigned bannerAlpha=unsigned(std::clamp((m_sim.playerY-64)*191/64+64,64.0f,255.0f));
            const DWORD bannerMod=(DWORD(bannerAlpha*128/255)<<24)|0x00808080;
            if(m_spellBrush.alive())m_spellBrush.draw(d,bannerMod);
            if(m_spellName.alive())m_spellName.draw(d,bannerMod);
        }
        if(layer==6)for(const auto&[id,circle]:m_spawnCircles)circle.draw(d,objects);
        for(const auto&e:m_effects)if(e.animation.layer()==layer){
            if(e.animation.scriptId()==294)e.animation.drawLegacyRaster(d);
            else e.animation.draw(d,objects);
        }
    }
    for(const auto&[id,item]:m_itemVisuals)item.draw(d,objects);
    m_deathFlash.draw(d);for(const auto&a:m_deathParticles)a.draw(d);
    d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
}
void LevelScene::drawAimOutside(IDirect3DDevice9*d){
    // retail routine protects the inside using depth. Four non-overlapping scissors
    // produce the same mask on the D3D9 host without a depth surface.
    const LONG l=std::clamp(LONG(320+m_sim.cameraX-m_sim.photoWidth/2),128L,512L);
    const LONG r=std::clamp(LONG(320+m_sim.cameraX+m_sim.photoWidth/2),128L,512L);
    const LONG t=std::clamp(LONG(16+m_sim.cameraY-m_sim.photoHeight/2),16L,464L);
    const LONG b=std::clamp(LONG(16+m_sim.cameraY+m_sim.photoHeight/2),16L,464L);
    const RECT outside[]={{128,16,512,t},{128,b,512,464},{128,t,l,b},{r,t,512,b}};
    for(const auto&rect:outside)if(rect.left<rect.right&&rect.top<rect.bottom){
        d->SetScissorRect(&rect);for(const auto&a:m_aimOutside)a.draw(d);
    }
}
void LevelScene::renderGameplay(IDirect3DDevice9*d,const EntranceLayer& entrance){
    if(!m_loaded||!d)return;
    if(m_capturePending)capturePhoto(d);
    drawWorld(d,m_sim.cameraState==1,entrance);
    const RECT field{128,16,512,464};d->SetScissorRect(&field);d->SetRenderState(D3DRS_SCISSORTESTENABLE,TRUE);
    for(const auto&a:m_camera)a.draw(d);
    if(m_sim.cameraState==0||m_sim.cameraState==3)m_cameraStatus.draw(d);
    for(const auto&a:m_percent)a.draw(d);
    if(m_sim.cameraState==1)for(const auto&a:m_aim)a.drawLegacyRaster(d);
    // Retail restores the full-window viewport before the layer-7 callback.
    d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    if(entrance)entrance(d,7);
    for(const auto&a:m_borders)a.draw(d);
    // front.anm script 12 markers sit on layer 8, i.e. over the layer-7 border
    // plate; they stay outside the field scissor because they live in the
    // 128px side gutters.
    for(const auto&leaf:m_leafMarks)leaf.draw(d);
    for(const auto&leaf:m_leafFades)leaf.draw(d);
    m_intro.draw(d);for(const auto&a:m_timer)a.draw(d);
    const unsigned alpha=unsigned(std::clamp((m_sim.playerY-64)*191/64+64,64.0f,255.0f));const DWORD white=(alpha<<24)|0xFFFFFF;
    char text[64];
    std::snprintf(text,sizeof(text),"HiScore %.7d",std::max(m_sessionHighScore,m_sim.highScore));ascii(d,text,128,20,white);
    std::snprintf(text,sizeof(text),"  Score %.7d",m_sim.score);ascii(d,text,128,32,white);
    std::snprintf(text,sizeof(text),"Photo %02d/%02d",m_sim.photos,m_sim.requiredPhotos);ascii(d,text,400,20,(alpha<<24)|0xDFEFFF);
    drawPhotos(d);
    // Retail paints the case-0x23 orange leaf and white flash on layer 8,
    // above the layer-7 photo frame, so they must be drawn after drawPhotos.
    for(const auto&flash:m_leafFlashes)flash.draw(d);
    std::snprintf(text,sizeof(text),"%2d-%d",m_levelProfile.level+1,m_levelProfile.scene+1);ascii(d,text,464,32,white);
    if(const DWORD opacity=m_sim.shutterFlashAlpha()){
        platform::drawQuad(d,nullptr,128,16,384,448,(opacity<<24)|0xFFAFCF);
    }
}
void LevelScene::render(IDirect3DDevice9*d,const EntranceLayer& entrance){
    if(!m_loaded||!d)return;
    if(!m_menuOpen){
        renderGameplay(d,entrance);
    }else if(m_menuCapturePending){
        if(m_gameFrame.renderTarget(d,640,480)){Target target(d,m_gameFrame);if(target.active)renderGameplay(d,entrance);}
        else renderGameplay(d,entrance);
        if(m_menuFrame.renderTarget(d,128,128)){
            Target target(d,m_menuFrame);
            if(target.active){
                constexpr float sourceBiasX=0.25f-384.0f/256.0f;
                constexpr float sourceBiasY=0.25f-448.0f/256.0f;
                platform::drawQuad(d,m_gameFrame.get(),0,0,128,128,0xFFFFFFFF,
                                   (128+sourceBiasX)/640,(16+sourceBiasY)/480,
                                   (512+sourceBiasX)/640,(464+sourceBiasY)/480,
                                   false,0,true,D3DTEXF_POINT);
                m_menu[0].setOffset(0.5f,0.5f);
                m_menuCapturePending=false;
            }
        }
    }
    if(m_menuOpen){
        if(m_gameFrame.get())platform::drawQuad(d,m_gameFrame.get(),0,0,640,480);
        if(m_menuKind==MenuKind::ReplayList||m_menuKind==MenuKind::ReplayName){
            // The save states retain the result page's slot-zero panel.  It
            // scales the captured 384x448 field from menuFrame and provides
            // the same semitransparent filter/mask as the retail page.
            for(int i=0;i<m_menuCount;++i)m_menu[i].draw(d);
            drawReplaySave(d);
            return;
        }
        for(int i=0;i<m_menuCount;++i)m_menu[i].draw(d);
        if(m_menuKind==MenuKind::Success)m_bestPhoto.drawPixelAligned(d);
        // 0x429C80 only prints the state-5 statistics; the eight-tick close wait
        // (state 6) keeps drawing the fading animations but not the numbers.
        if(m_menuKind==MenuKind::Success&&!m_playbackOutcome){
            if(m_menuAction==MenuAction::None){
                char text[80];const DWORD color=(DWORD(std::min(255,m_menuTicks*255/32))<<24)|0xFFFFFF;
                // 0x429C80 compares the shown slot with 0x429450's highest-scoring
                // slot: only that one gets the "Best Shot" prefix, others "Shot".
                if(m_bestSlot>=0){
                    const bool best=m_bestSlot==runtimeBestSlot();
                    std::snprintf(text,sizeof(text),best?"  Best Shot   %.6d":"       Shot   %.6d",
                                  m_photographs[std::size_t(m_bestSlot)].score);
                    ascii(d,text,230,290,color);
                }
                std::snprintf(text,sizeof(text),"      Score  %.7d",m_sim.score);ascii(d,text,230,40,color);
                std::snprintf(text,sizeof(text)," High Score  %.7d",std::max(m_sessionHighScore,m_sim.highScore));ascii(d,text,230,54,color);
                std::snprintf(text,sizeof(text),"Total Score %.8u",m_profileTotal+unsigned(std::max(0,std::max(m_sim.score,m_sessionHighScore)-m_profileHigh)));ascii(d,text,230,68,color);
                const double slow=m_presentedFrames?100*m_slowFrames/(m_presentedFrames+m_slowFrames):0;
                std::snprintf(text,sizeof(text),"  Slow Rate      %2.0f%%",slow);ascii(d,text,230,82,(color&0xFF000000)|0xD0D0E0);
                if(m_bestOverwriteTicks>0)ascii(d,"BestShot was overwrited!",212,224,0xFFFFFFFF);
            }
        }
        if(m_menuKind==MenuKind::Failure&&m_menuAction==MenuAction::None)
            for(const auto&a:m_failureText)a.draw(d);
    }
}
void LevelScene::drawReplaySave(IDirect3DDevice9*d){
    // 0x429C80 states 13/14: plain 9px ascii rows over the frozen result frame.
    char text[96],level[8],scene[8];
    auto dateParts=[&](uint32_t timestamp){
        const std::time_t stamp=timestamp;
        const std::tm*tm=std::localtime(&stamp);
        const int mon=tm?tm->tm_mon+1:0,day=tm?tm->tm_mday:0;
        const int hour=tm?tm->tm_hour:0,minute=tm?tm->tm_min:0;
        return std::array<int,4>{mon,day,hour,minute};
    };
    if(m_menuKind==MenuKind::ReplayList){
        ascii(d,"Select Replay Number",160,32);
        for(int k=0;k<format::kReplayNumberedSlots;++k){
            const DWORD color=k==m_replaySelection?0xFFFFFFFFu:0xFF404040u;
            const auto&slot=m_replaySlots[std::size_t(k)];
            if(slot.exists){
                const auto&header=slot.header;
                if(header.level==10)std::strcpy(level,"EX");
                else std::snprintf(level,sizeof(level),"%2d",header.level+1);
                std::snprintf(scene,sizeof(scene),"%d",header.scene+1);
                const auto date=dateParts(header.timestamp);
                std::snprintf(text,sizeof(text),"No.%.2d %s %s-%s %.2d/%.2d %.2d:%.2d %6d",
                              k+1,header.name.c_str(),level,scene,
                              date[0],date[1],date[2],date[3],int(header.score));
            }else{
                // 0x429C80 formats the empty slot as
                // "No.%.2d %s %s-%s %s ------" with the four dashed fields,
                // which keeps the "-- -" level/scene separators intact.
                std::snprintf(text,sizeof(text),
                              "No.%.2d %s %s-%s %s ------",k+1,
                              "--------","--","-","--/-- --:--");
            }
            ascii(d,text,144,64+18*k,color);
        }
        return;
    }

    ascii(d,"Replay Name Regist",160,32);
    const auto&header=m_replay.header;
    if(header.level==10)std::strcpy(level,"EX");
    else std::snprintf(level,sizeof(level)," %d",header.level+1);
    std::snprintf(scene,sizeof(scene),"%d",header.scene+1);
    const auto date=dateParts(header.timestamp);
    const std::string name(m_replayName.begin(),m_replayName.end());
    // 0x429C80 draws the insertion caret before the "No." line.
    ascii(d,"_",198+9*m_replayNameLength,128,0xA0FFFFC0);
    std::snprintf(text,sizeof(text),"No.%.2d %s %s-%s %.2d/%.2d %.2d:%.2d %6d",
                  m_replaySelection+1,name.c_str(),level,scene,
                  date[0],date[1],date[2],date[3],int(header.score));
    ascii(d,text,144,128);
    for(int row=0;row<6;++row){
        for(int col=0;col<16;++col){
            const int index=col+16*row;
            char glyph[2]={kReplayCharacters[index],0};
            if(row==5){
                if(col==13)glyph[0]=char(0x81);
                else if(col==14)glyph[0]=char(0x7F);
                else if(col==15)glyph[0]=char(0x80);
            }
            // 0x429C80 pulses the selected cell between 1.2x and 2.0x over a
            // 32-frame triangle and lifts it by (scale-1)*8 pixels. The glyph
            // origin also moves right by the scale value.
            if(index==m_replayNameCursor){
                const int phase=m_menuTicks%16;
                const float scale=(m_menuTicks%32)>=16
                    ?2.0f-float(phase)*0.8f/16.0f
                    :float(phase)*0.8f/16.0f+1.2f;
                const int glyphId=int(static_cast<unsigned char>(glyph[0]))-32;
                m_ascii.draw(d,glyphId,220+12*col+scale,320+16*row-(scale-1.0f)*8.0f,
                             0xFFFFFFC0u,scale,scale);
            }else ascii(d,glyph,220+12*col,320+16*row,0xC0C0C0C0u);
        }
    }
}
}
