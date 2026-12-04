#include "platform/gfx.hpp"
#include <algorithm>
#include <array>
#include <cstring>

void IDirect3DDevice9::SetViewport(const D3DVIEWPORT9 *value) {
    viewport=*value;
    glViewport(viewport.X,target?viewport.Y:480-viewport.Y-viewport.Height,viewport.Width,viewport.Height);
    glUniform4f(viewportUniform,viewport.X,viewport.Y,viewport.Width,viewport.Height);
    glUniform1f(orientation,target?-1:1);
}
void IDirect3DDevice9::SetScissorRect(const RECT *rect) {
    glScissor(rect->left,target?rect->top:480-rect->bottom,rect->right-rect->left,rect->bottom-rect->top);
}
void IDirect3DDevice9::SetRenderState(int state,DWORD value) {
    switch(state){
    case D3DRS_SCISSORTESTENABLE: if(value)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);break;
    case D3DRS_DESTBLEND: additive=value==D3DBLEND_ONE;break;
    case D3DRS_FOGSTART: std::memcpy(&fogStart,&value,4);break;
    case D3DRS_FOGEND: std::memcpy(&fogEnd,&value,4);break;
    case D3DRS_FOGENABLE: fogEnabled=value!=0;break;
    case D3DRS_FOGCOLOR: fogColor=value; glUniform3f(fogRgb,((value>>16)&255)/255.f,((value>>8)&255)/255.f,(value&255)/255.f);break;
    }
}
void IDirect3DDevice9::Clear(unsigned count,const D3DRECT *rect,int,DWORD color,float,int) {
    if(count){glEnable(GL_SCISSOR_TEST);SetScissorRect(rect);}
    glClearColor(((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,(color>>24)/255.f);
    glClear(GL_COLOR_BUFFER_BIT);
    if(count)glDisable(GL_SCISSOR_TEST);
}
void IDirect3DDevice9::bindTarget(IDirect3DTexture9 *texture) {
    target=texture;glBindFramebuffer(GL_FRAMEBUFFER,target?target->framebuffer:0);
    D3DVIEWPORT9 full{0,0,unsigned(target?target->width:640),unsigned(target?target->height:480),0,1};
    glDisable(GL_SCISSOR_TEST);SetViewport(&full);
}

namespace {
using Vec4=std::array<float,4>;
Vec4 transform(const Vec4 &position,const D3DMATRIX &matrix){
    Vec4 result{};
    for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col)result[col]+=position[row]*matrix.m[row][col];
    return result;
}
struct WorldVertex {float x,y,u,v; uint8_t rgba[4]; float depth,weight,fog;};
}
void IDirect3DDevice9::DrawPrimitiveUP(int,unsigned triangles,const void *vertices,unsigned stride) {
    if(!atlas || triangles!=2)return;
    const bool ground=(format&D3DFVF_XYZ)!=0;
    std::array<WorldVertex,4> stream{};
    for(unsigned index=0;index<4;++index){
        const auto *raw=static_cast<const uint8_t*>(vertices)+stride*index;
        const unsigned colorOffset=ground?12:16;
        Vec4 position{0,0,0,1};std::memcpy(position.data(),raw,12);
        auto &out=stream[index];DWORD color;std::memcpy(&color,raw+colorOffset,4);
        std::memcpy(&out.u,raw+colorOffset+4,8);
        out.rgba[0]=color>>16;out.rgba[1]=color>>8;out.rgba[2]=color;out.rgba[3]=color>>24;
        if(ground){
            const auto eye=transform(transform(position,transforms[D3DTS_WORLD]),transforms[D3DTS_VIEW]);
            const auto clip=transform(eye,transforms[D3DTS_PROJECTION]);
            out.x=clip[0]+clip[3]/viewport.Width;out.y=clip[1]-clip[3]/viewport.Height;
            out.depth=2*clip[2]-clip[3];out.weight=clip[3];
            if(fogEnabled && fogEnd!=fogStart)out.fog=std::clamp((eye[2]-fogStart)/(fogEnd-fogStart),0.f,1.f);
        }else{out.x=position[0]+0.5f;out.y=position[1]+0.5f;out.weight=1;}
    }
    glUniform1i(worldSpace,ground);glUniform1i(opaque,0);
    glBindTexture(GL_TEXTURE_2D,atlas->handle);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glBlendFunc(GL_SRC_ALPHA,additive?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
    glBufferData(GL_ARRAY_BUFFER,sizeof(stream),stream.data(),GL_STREAM_DRAW);
    glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),nullptr);
    glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(WorldVertex),reinterpret_cast<void*>(offsetof(WorldVertex,rgba)));
    glEnableVertexAttribArray(2);glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),reinterpret_cast<void*>(offsetof(WorldVertex,depth)));
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
}

namespace th95::platform {
bool Texture::renderTarget(IDirect3DDevice9 *device,int width,int height){
    if(m_texture&&m_texture->framebuffer&&width==m_width&&height==m_height)return true;
    Texture next;next.m_texture=new IDirect3DTexture9;
    auto &texture=*next.m_texture;texture.width=next.m_width=width;texture.height=next.m_height=height;
    glGenTextures(1,&texture.handle);glBindTexture(GL_TEXTURE_2D,texture.handle);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1,&texture.framebuffer);glBindFramebuffer(GL_FRAMEBUFFER,texture.framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture.handle,0);
    const bool valid=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER,device->target?device->target->framebuffer:0);
    if(valid)*this=std::move(next);
    return valid;
}
bool Texture::readPixels(IDirect3DDevice9 *device,int width,int height,std::vector<uint8_t>&bgra)const{
    if(!m_texture||!m_texture->framebuffer||width<1||height<1||width>m_width||height>m_height)return false;
    bgra.resize(size_t(width)*height*4);
    glBindFramebuffer(GL_FRAMEBUFFER,m_texture->framebuffer);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,bgra.data());
    glBindFramebuffer(GL_FRAMEBUFFER,device->target?device->target->framebuffer:0);
    if(glGetError()!=GL_NO_ERROR){bgra.clear();return false;}
    for(size_t offset=0;offset<bgra.size();offset+=4)std::swap(bgra[offset],bgra[offset+2]);
    return true;
}
}
