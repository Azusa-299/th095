#include "level_world.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace th95::scene {
namespace {
uint16_t u16(const std::vector<uint8_t>&d,std::size_t p){return d[p]|uint16_t(d[p+1])<<8;}
uint32_t u32(const std::vector<uint8_t>&d,std::size_t p){uint32_t v;std::memcpy(&v,d.data()+p,4);return v;}
float f32(const std::vector<uint8_t>&d,std::size_t p){float v;std::memcpy(&v,d.data()+p,4);return v;}
// Segment headers carry a bounding box after the two 16-bit ids: three centre
// offsets at +4/+8/+12 and three extents at +16/+20/+24.
float headerFloat(const format::StdSegment&s,int index){
    const std::size_t p=4+std::size_t(index)*4;
    return p+4<=s.header.size()?f32(s.header,p):0.0f;
}
using Vec=std::array<float,3>;
Vec sub(Vec a,Vec b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
float dot(Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
Vec cross(Vec a,Vec b){return {{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}};}
Vec normalized(Vec a){const float length=std::sqrt(dot(a,a));for(auto&v:a)v/=length;return a;}
// 0x4A869520 as stored by the camera setup: squared draw distance (about 2100).
constexpr float kDrawDistanceSquared=4410000.0f;
}
bool LevelWorld::load(Archive&a,IDirect3DDevice9*d,const char*stdName){
    std::string stdFile=stdName?stdName:"world01.std";
    std::string anmFile=stdFile;
    const auto dot=anmFile.rfind('.');
    if(dot!=std::string::npos)anmFile.replace(dot,std::string::npos,".anm");
    const auto*entry=a.find(stdFile.c_str());if(!entry)return false;const auto data=a.extract(*entry);
    if(!m_model.parse(data)||!m_texture.load(a,anmFile.c_str(),d))return false;
    m_instances.clear();m_script.clear();m_vms.clear();m_screenVms.clear();m_recordSlot.clear();
    for(std::size_t p=u32(data,4);p+16<=data.size();p+=16){const auto object=u16(data,p);if(object==65535)break;if(object>=m_model.segments.size())return false;m_instances.push_back({object,{{f32(data,p+4),f32(data,p+8),f32(data,p+12)}}});}
    for(std::size_t p=u32(data,8);p+8<=data.size();){
        if(u32(data,p)==UINT32_MAX)break;
        const auto size=u16(data,p+6);if(size<8||p+size>data.size())return false;
        format::EclCommand c;c.time=u32(data,p);c.opcode=u16(data,p+4);c.offset=uint32_t(p-u32(data,8));c.args.assign(data.begin()+p+8,data.begin()+p+size);m_script.push_back(c);p+=size;
    }
    restart();return !m_instances.empty()&&!m_script.empty();
}
void LevelWorld::restart(){
    m_pc=0;m_clock=0;m_eye={{0,0,-100}};m_facing={{0,270,600}};m_up={{0,1,0}};m_fov=.5235988f;m_fogStart=240;m_fogEnd=800;m_fogColor=0xFF000000;m_eyeTween={};m_facingTween={};m_fogTween={};m_fogColorTween={};
    m_cameraEffect=0;m_effectClock=0;m_cameraOffset={};
    // 0x402C80 creates a world VM per STD record. The first eight screen slots
    // start from those scripts but STD opcode 14 can restart them independently.
    m_vms.clear();m_recordSlot.assign(m_model.segments.size(),{});
    for(std::size_t i=0;i<m_model.segments.size();++i){
        m_recordSlot[i].resize(m_model.segments[i].records.size());
        for(std::size_t r=0;r<m_model.segments[i].records.size();++r){
            m_recordSlot[i][r]=int(m_vms.size());
            m_vms.emplace_back();
            const auto script=m_texture.scriptIdAt(m_model.segments[i].records[r].type&0xFFFFu);
            if(script)m_vms.back().start(m_texture,*script);
        }
    }
    m_screenVms.assign(8,{});
    for(std::size_t slot=0;slot<std::min<std::size_t>(8,m_vms.size());++slot)
        m_screenVms[slot]=m_vms[slot];
}
void LevelWorld::update(float scale){
    // 0x402680 advances record VMs before the STD camera timeline.
    for(auto &vm:m_vms)vm.update(scale);
    for(auto &vm:m_screenVms)vm.update(scale);
    const auto vec=[](const auto&c,int n){return Vec{{c.number(n),c.number(n+1),c.number(n+2)}};};
    for(int budget=0;budget<128&&m_pc<m_script.size();++budget){
        const auto&c=m_script[m_pc];if(c.time>std::floor(m_clock))break;++m_pc;
        switch(c.opcode){
        case 1:{const auto i=std::find_if(m_script.begin(),m_script.end(),[&](const auto&v){return int(v.offset)==c.integer(0);});if(i==m_script.end())return;m_pc=std::size_t(i-m_script.begin());m_clock=float(c.integer(1));break;}
        case 2:m_eye=vec(c,0);break;case 4:m_facing=vec(c,0);break;case 6:m_up=vec(c,0);break;
        case 3:m_eyeTween={m_eye,vec(c,2),0,float(c.integer(0)),c.integer(1)};break;
        case 5:m_facingTween={m_facing,vec(c,2),0,float(c.integer(0)),c.integer(1)};break;
        case 7:m_fov=c.number(0);break;
        case 8:m_fogStart=c.number(1);m_fogEnd=c.number(2);m_fogColor=DWORD(c.integer(0));m_fogColorTween.to=m_fogColor;break;
        case 9:m_fogTween={{{m_fogStart,m_fogEnd,0}},{{c.number(3),c.number(4),0}},0,float(c.integer(0)),c.integer(1)};
               m_fogColorTween={m_fogColor,DWORD(c.integer(2)),0,float(c.integer(0)),c.integer(1)};break;
        case 12:m_cameraEffect=c.integer(0);break;
        // 0x403440 opcode 14: (VM slot, script). A negative script clears the
        // slot's visible bit; otherwise the slot is reset and restarted. Much
        // of the stage backdrop is only wired up here (world07 starts three
        // slots this way even though its STD declares a single record).
        case 14:{
            const int slot=c.integer(0),script=c.integer(1);
            if(slot<0)break;
            if(std::size_t(slot)>=m_screenVms.size())m_screenVms.resize(std::size_t(slot)+1);
            if(script<0)m_screenVms[slot].setEnabled(false);
            else{m_screenVms[slot].setEnabled(true);m_screenVms[slot].start(m_texture,script);}
            break;
        }
        case 10:m_eyeTween={m_eye,vec(c,5),0,float(c.integer(0)),c.integer(1),vec(c,2),vec(c,8),true};break;
        case 11:m_facingTween={m_facing,vec(c,5),0,float(c.integer(0)),c.integer(1),vec(c,2),vec(c,8),true};break;
        default:break;
        }
    }
    const auto tween=[&](Tween&t,Vec&value){
        if(t.duration<=0)return;
        t.time+=scale;float u=std::min(1.0f,t.time/t.duration);
        if(t.mode>=1&&t.mode<=3)u=std::pow(u,float(t.mode+1));
        else if(t.mode>=4&&t.mode<=6)u=1-std::pow(1-u,float(t.mode-2));
        for(int i=0;i<3;++i){
            if(t.hermite){
                const float a=(u-1)*(u-1)*(2*u+1),b=u*u*(3-2*u);
                const float c=(1-u)*(1-u)*u,d=(u-1)*u*u;
                value[i]=a*t.from[i]+b*t.to[i]+c*t.tangentFrom[i]+d*t.tangentTo[i];
            }else value[i]=t.from[i]+(t.to[i]-t.from[i])*u;
        }
    };
    tween(m_eyeTween,m_eye);tween(m_facingTween,m_facing);Vec fog{{m_fogStart,m_fogEnd,0}};tween(m_fogTween,fog);m_fogStart=fog[0];m_fogEnd=fog[1];
    if(m_fogColorTween.duration>0){
        m_fogColorTween.time+=scale;
        float u=std::min(1.0f,m_fogColorTween.time/m_fogColorTween.duration);
        if(m_fogColorTween.mode==1)u*=u;
        DWORD color=0;
        for(int shift=0;shift<32;shift+=8){
            const double from=double((m_fogColorTween.from>>shift)&255);
            const double to=double((m_fogColorTween.to>>shift)&255);
            color|=DWORD(uint32_t(from+(to-from)*u))<<shift;
        }
        m_fogColor=color;
    }
    // 0x403440 opcode 12 drives the camera's extra eye offset and roll. The
    // LookAt setup (0x425AA0) adds the offset to the eye only, not the target.
    if(m_cameraEffect){
        const float period=m_cameraEffect==3?4800.0f:m_cameraEffect==4?2048.0f:480.0f;
        const float angle=(m_effectClock*3.1415927f+m_effectClock*3.1415927f)/period-3.1415927f;
        const float s=std::sin(angle),c=std::cos(angle);
        if(m_cameraEffect==1)m_cameraOffset[0]=s*40;
        else if(m_cameraEffect==2){m_cameraOffset[0]=s*70;m_up[0]=-s*.1f;}
        else if(m_cameraEffect==3){m_up[0]=s;m_up[2]=c;}
        else if(m_cameraEffect==4){m_cameraOffset[0]=s*30;m_cameraOffset[2]=c*30;m_up[0]=-s*.1f;}
        m_effectClock+=scale;if(int(m_effectClock)>=int(period))m_effectClock=0;
    }
    m_clock+=scale;
}
void LevelWorld::draw(IDirect3DDevice9*d,DWORD modulation) const{
    if(!d)return;
    // retail routine: view = LookAtLH(eye, eye+facing, up); op4/op5 carry a
    // direction vector (normalized each frame at retail address), not a target
    // point. Projection is PerspectiveFovLH(fov, 384/448, 30, 1800).
    // Everything is projected on the CPU into viewport space (128,16,384,448)
    // and drawn as XYZRHW quads, mirroring the original's CPU-projection path.
    Vec eye=m_eye;for(int k=0;k<3;++k)eye[k]+=m_cameraOffset[k];
    const Vec z=normalized(sub(m_facing,m_cameraOffset)),x=normalized(cross(m_up,z)),y=cross(z,x);
    D3DMATRIX view{};for(int i=0;i<3;++i){view.m[i][0]=x[i];view.m[i][1]=y[i];view.m[i][2]=z[i];}view._41=-dot(x,eye);view._42=-dot(y,eye);view._43=-dot(z,eye);view._44=1;
    D3DMATRIX projection{};const float sy=1/std::tan(m_fov/2);projection._11=sy/(384.0f/448);projection._22=sy;projection._33=1800.0f/1770;projection._34=1;projection._43=-54000.0f/1770;
    D3DVIEWPORT9 saved{};d->GetViewport(&saved);const D3DVIEWPORT9 viewport{128,16,384,448,0,1};d->SetViewport(&viewport);
    // Every layer pass begins with the stage's background colour (the STD op8/9
    // fog colour); anything the backdrop geometry does not cover (world10's sky
    // above the horizon, for instance) stays that colour instead of black.
    const D3DRECT fieldClear{128,16,512,464};
    d->Clear(1,&fieldClear,D3DCLEAR_TARGET,m_fogColor,1,0);
    D3DMATRIX identity{};identity._11=identity._22=identity._33=identity._44=1;
    d->SetTransform(D3DTS_WORLD,&identity);
    d->SetTransform(D3DTS_VIEW,&view);
    d->SetTransform(D3DTS_PROJECTION,&projection);
    const auto fogValue=[&](D3DRENDERSTATETYPE state,float value){DWORD bits;std::memcpy(&bits,&value,4);d->SetRenderState(state,bits);};
    fogValue(D3DRS_FOGSTART,m_fogStart);
    fogValue(D3DRS_FOGEND,m_fogEnd);
    d->SetRenderState(D3DRS_FOGCOLOR,m_fogColor);
#ifndef __EMSCRIPTEN__
    d->SetRenderState(D3DRS_FOGVERTEXMODE,D3DFOG_LINEAR);
    d->SetRenderState(D3DRS_FOGTABLEMODE,D3DFOG_NONE);
    d->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);d->SetRenderState(D3DRS_ZENABLE,FALSE);d->SetRenderState(D3DRS_LIGHTING,FALSE);d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);d->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_MODULATE);d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);d->SetTextureStageState(0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
    d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
#endif
    struct Vertex {float x,y,z,rhw;DWORD color;float u,v;};
    struct GroundVertex {float x,y,z;DWORD color;float u,v;};
    const auto project=[&](const Vec&p,Vertex&out)->bool{
        const float vx=p[0]*view.m[0][0]+p[1]*view.m[1][0]+p[2]*view.m[2][0]+view._41;
        const float vy=p[0]*view.m[0][1]+p[1]*view.m[1][1]+p[2]*view.m[2][1]+view._42;
        const float vz=p[0]*view.m[0][2]+p[1]*view.m[1][2]+p[2]*view.m[2][2]+view._43;
        if(vz<=0.0f)return false;
        out.x=128+((vx*projection._11)/vz+1)*192;
        out.y=16+(1-(vy*projection._22)/vz)*224;
        out.z=(vz*projection._33+projection._43)/vz;
        out.rhw=1/vz;
        return true;
    };
    // Retail 0x402750 draws the VM slots directly in screen space, before the
    // per-layer passes. Modes 0..3 are absolute 640x480 quads anchored at the
    // ANM position: world07's cloud layers and moon, world08's field glow and
    // world09's night sky all live here. STD instance offsets and the 0x4031A0
    // culling only apply to the world-space modes (4 and above).
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);
    d->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    for(const auto&vm:m_screenVms){
        if(!vm.visible())continue;
        const unsigned mode=vm.renderMode();
        if(mode>3){
            // world09's additive star-field rings (opcode 84) are screen-space
            // polygon bands; AnmAnimation already builds the retail band.
            if(mode==9)vm.draw(d,modulation);
            continue;
        }
        const auto*s=m_texture.sprite(vm.spriteId());if(!s)continue;
        const int pageWidth=m_texture.pageWidth(s->page),pageHeight=m_texture.pageHeight(s->page);
        if(pageWidth<=0||pageHeight<=0)continue;
        DWORD tint=0;
        for(int shift=0;shift<32;shift+=8)tint|=std::min<DWORD>(255,((vm.color()>>shift)&255)*((modulation>>shift)&255)/128)<<shift;
        const float u=float(s->u)/pageWidth+vm.scrollU(),v=float(s->v)/pageHeight+vm.scrollV();
        const float du=float(s->w)/pageWidth,dv=float(s->h)/pageHeight;
        const float w=s->w*vm.scaleX(),h=s->h*vm.scaleY();
        // 0x43F4A0/0x43F760: anchor 0 centers (mode 0 floors the centre before
        // expanding), anchor 1 uses the position as the left/top edge and anchor
        // 2 as the right/bottom edge.
        float x0,x1,y0,y1;
        switch(vm.anchorX()){case 1:x0=vm.x();x1=x0+w;break;case 2:x0=vm.x()-w;x1=vm.x();break;default:x0=std::floor(vm.x()-w*.5f);x1=x0+w;break;}
        switch(vm.anchorY()){case 1:y0=vm.y();y1=y0+h;break;case 2:y0=vm.y()-h;y1=vm.y();break;default:y0=std::floor(vm.y()-h*.5f);y1=y0+h;break;}
        float cx[4]={x0,x1,x0,x1},cy[4]={y0,y0,y1,y1};
        if(mode==1||mode==3){
            // 0x43FA40 rotates the four corner offsets around the position.
            const float angle=vm.rotation(),c=std::cos(angle),sn=std::sin(angle);
            for(int k=0;k<4;++k){
                const float ox=cx[k]-vm.x(),oy=cy[k]-vm.y();
                cx[k]=vm.x()+ox*c-oy*sn;cy[k]=vm.y()+ox*sn+oy*c;
            }
        }else if(mode==0){
            // 0x43ECD0 snaps pre-transformed quads with rint(v)-0.5. Modes 2/3
            // keep the exact projected position (0x43F760 calls with a3=0).
            for(int k=0;k<4;++k){cx[k]=std::nearbyint(cx[k])-.5f;cy[k]=std::nearbyint(cy[k])-.5f;}
        }
        const Vertex quad[]={{cx[0],cy[0],vm.z(),1,tint,u,v},{cx[1],cy[1],vm.z(),1,tint,u+du,v},
                             {cx[2],cy[2],vm.z(),1,tint,u,v+dv},{cx[3],cy[3],vm.z(),1,tint,u+du,v+dv}};
        d->SetTexture(0,m_texture.pageTexture(s->page));
#ifndef __EMSCRIPTEN__
        d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
#endif
        d->SetRenderState(D3DRS_DESTBLEND,vm.additive()?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA);
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
    }
    d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    // The original renders the world in per-layer passes (retail routine(0..3)):
    // every layer-0 ground quad is drawn before any tree quad, so ground
    // slices further ahead never overdraw nearer trees. Keep that order.
    struct Item {int layer;std::size_t instance;std::size_t record;};
    std::vector<Item> items;
    for(std::size_t i=0;i<m_instances.size();++i) {
        const auto&segment=m_model.segments[m_instances[i].object];
        // 0x4031A0 culls the whole instance before any of its records are
        // emitted: the segment box centre is folded into the instance position,
        // then rejected when it is farther than the draw limit or when its depth
        // along the view direction leaves [80, 1280 + radius]. Retail drops the
        // entire world this way while the STD camera looks up and forward, which
        // is why the field under a declaration card shows only the enm layers.
        const Vec centre{{m_instances[i].position[0]+headerFloat(segment,0),
                          m_instances[i].position[1]+headerFloat(segment,1),
                          m_instances[i].position[2]+headerFloat(segment,2)}};
        const Vec extent{{headerFloat(segment,3),headerFloat(segment,4),headerFloat(segment,5)}};
        const Vec offset{{centre[0]+extent[0]*.5f-m_eye[0],centre[1]+extent[1]*.5f-m_eye[1],centre[2]+extent[2]*.5f-m_eye[2]}};
        if(dot(offset,offset)>kDrawDistanceSquared)continue;
        const float depth=dot(offset,z);
        if(depth>std::sqrt(dot(extent,extent))/2+1280.0f||depth<80.0f)continue;
        const int layer=segment.header.size()>=4?int(u16(segment.header,2)):0;
        for(std::size_t r=0;r<segment.records.size();++r)items.push_back({layer,i,r});
    }
    std::stable_sort(items.begin(),items.end(),[](const Item&a,const Item&b){return a.layer<b.layer;});
    for(const auto&item:items) {
        const auto&i=m_instances[item.instance];
        const auto&r=m_model.segments[i.object].records[item.record];
        const auto &animation=m_vms[std::size_t(m_recordSlot[i.object][item.record])];
        if(!animation.visible())continue;
        const int renderType=int(animation.renderMode());
        // Modes 0..3 were already emitted by the screen-space pass above.
        if(renderType<4)continue;
        const auto*s=m_texture.sprite(animation.spriteId());if(!s)continue;
        const Vec center{{i.position[0]+r.x+animation.x(),i.position[1]+r.y+animation.y(),i.position[2]+r.z+animation.z()}};
        DWORD tint=0;
        for(int shift=0;shift<32;shift+=8)tint|=std::min<DWORD>(255,((animation.color()>>shift)&255)*((modulation>>shift)&255)/128)<<shift;
        const float u=s->u/m_texture.pageWidth(s->page)+animation.scrollU(),v=s->v/m_texture.pageHeight(s->page)+animation.scrollV(),du=s->w/m_texture.pageWidth(s->page),dv=s->h/m_texture.pageHeight(s->page);
        d->SetTexture(0,m_texture.pageTexture(s->page));
        if(renderType==8){
            // 0x402F60 overrides scale from nonzero record dimensions; 0x440C10
            // then applies all three ANM rotation axes before translation.
            const float hw=(r.width!=0?r.width:s->w*animation.scaleX())*.5f;
            const float hh=(r.height!=0?r.height:s->h*animation.scaleY())*.5f;
            // 0x440C10 shifts the world transform by half the record extent per
            // anchor; unlike modes 0..3 anchor 1 puts the position on the
            // far edge and anchor 2 on the near edge (world07's steps rely on
            // anchor 2 to sit between the two railings).
            Vec anchored=center;
            if(animation.anchorX()==1)anchored[0]-=hw;
            else if(animation.anchorX()==2)anchored[0]+=hw;
            if(animation.anchorY()==1)anchored[1]-=hh;
            else if(animation.anchorY()==2)anchored[1]+=hh;
            GroundVertex quad[]={{-hw,-hh,0,tint,u,v},{hw,-hh,0,tint,u+du,v},
                                 {-hw,hh,0,tint,u,v+dv},{hw,hh,0,tint,u+du,v+dv}};
            for(auto &q:quad){
                const float cx=std::cos(animation.rotationX()),sx=std::sin(animation.rotationX());
                const float cy=std::cos(animation.rotationY()),sy=std::sin(animation.rotationY());
                const float cz=std::cos(animation.rotation()),sz=std::sin(animation.rotation());
                const float ry=q.y*cx-q.z*sx,rz=q.y*sx+q.z*cx;
                const float rx=q.x*cy+rz*sy;
                q.z=-q.x*sy+rz*cy+anchored[2];
                q.x=rx*cz-ry*sz+anchored[0];q.y=rx*sz+ry*cz+anchored[1];
            }
            d->SetRenderState(D3DRS_FOGENABLE,TRUE);
            d->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1);
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(GroundVertex));
        }else{
            // Billboard (retail routines): screen size is the projected
            // length of one world unit along the camera right axis times
            // record size / 2, centered on the projected record position.
            Vertex c0,c1;
            if(!project(center,c0)||c0.z<0||c0.z>1||!project({{center[0]+x[0],center[1]+x[1],center[2]+x[2]}},c1))continue;
            const Vec offset=sub(center,m_eye);
            const float distance=std::sqrt(dot(offset,offset));
            if(renderType==6&&distance>=m_fogEnd)continue;
            const float fog=renderType==6?std::clamp((distance-m_fogStart)/(m_fogEnd-m_fogStart),0.0f,1.0f):0;
            DWORD color=0;
            for(int shift=0;shift<32;shift+=8){
                const DWORD channel=(tint>>shift)&255;
                // Alpha keeps fading out so the field behind shows through, but
                // the colour channels blend towards the stage fog colour, which
                // is not black on the daylight worlds.
                if(shift==24)color|=DWORD(float(channel)*(1-fog))<<shift;
                else{
                    const DWORD target=(m_fogColor>>shift)&255;
                    color|=DWORD(float(channel)*(1-fog)+float(target)*fog)<<shift;
                }
            }
            const float dx=c1.x-c0.x,dy=c1.y-c0.y,dz=c1.z-c0.z;
            const float unit=std::sqrt(dx*dx+dy*dy+dz*dz);
            const float hw=unit*r.width/4,hh=unit*r.height/4;
            const Vertex quad[]={{c0.x-hw,c0.y-hh,c0.z,1,color,u,v},{c0.x+hw,c0.y-hh,c0.z,1,color,u+du,v},
                                 {c0.x-hw,c0.y+hh,c0.z,1,color,u,v+dv},{c0.x+hw,c0.y+hh,c0.z,1,color,u+du,v+dv}};
            d->SetRenderState(D3DRS_FOGENABLE,FALSE);
            d->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
        }
    }
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);
    d->SetTexture(0,nullptr);d->SetViewport(&saved);
}
}
