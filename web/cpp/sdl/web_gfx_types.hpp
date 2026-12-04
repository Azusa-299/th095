#pragma once
#include <cstdint>
#include <GLES3/gl3.h>

using DWORD = std::uint32_t;
using COLORREF = DWORD;
using LONG = long;
using UINT = unsigned;
constexpr COLORREF RGB(unsigned red,unsigned green,unsigned blue){return red|(green<<8)|(blue<<16);}
struct RECT {LONG left,top,right,bottom;};
using D3DRECT=RECT;
struct D3DVIEWPORT9 {unsigned X,Y,Width,Height;float MinZ,MaxZ;};
union D3DMATRIX {
    float m[4][4];
    struct {float _11,_12,_13,_14,_21,_22,_23,_24,_31,_32,_33,_34,_41,_42,_43,_44;};
};
enum {FALSE,TRUE};
enum {D3DRS_SCISSORTESTENABLE,D3DRS_FOGSTART,D3DRS_FOGEND,D3DRS_FOGCOLOR,D3DRS_FOGENABLE,D3DRS_DESTBLEND};
using D3DRENDERSTATETYPE=int;
enum {D3DBLEND_INVSRCALPHA,D3DBLEND_ONE,D3DCLEAR_TARGET,D3DPT_TRIANGLESTRIP};
enum {D3DFVF_XYZ=1,D3DFVF_XYZRHW=2,D3DFVF_DIFFUSE=4,D3DFVF_TEX1=8};
enum {D3DTS_WORLD,D3DTS_VIEW,D3DTS_PROJECTION};
enum D3DTEXTUREFILTERTYPE { D3DTEXF_POINT, D3DTEXF_LINEAR };
struct IDirect3DTexture9 {
    GLuint handle=0, framebuffer=0;
    int width=0,height=0;
    void Release() { if(framebuffer)glDeleteFramebuffers(1,&framebuffer);glDeleteTextures(1,&handle);delete this; }
};
struct IDirect3DDevice9 {
    GLuint program = 0, buffer = 0;
    GLuint white=0;
    GLint viewportUniform=-1, orientation=-1, worldSpace=-1, fogRgb=-1;
    D3DVIEWPORT9 viewport{0,0,640,480,0,1};
    IDirect3DTexture9 *target=nullptr,*atlas=nullptr;
    D3DMATRIX transforms[3]{};
    DWORD format=0,fogColor=0;
    float fogStart=0,fogEnd=1;
    bool additive=false,fogEnabled=false;
    GLint opaque = -1;
    bool init();
    void shutdown();
    void SetViewport(const D3DVIEWPORT9 *value);
    void GetViewport(D3DVIEWPORT9 *value) const {*value=viewport;}
    void SetScissorRect(const RECT *rect);
    void SetRenderState(int state,DWORD value);
    void Clear(unsigned count,const D3DRECT *rect,int,DWORD color,float,int);
    void SetTransform(int slot,const D3DMATRIX *matrix){transforms[slot]=*matrix;}
    void SetFVF(DWORD value){format=value;}
    void SetTexture(int,IDirect3DTexture9 *value){atlas=value;}
    void DrawPrimitiveUP(int,unsigned,const void *vertices,unsigned stride);
    void bindTarget(IDirect3DTexture9 *texture);
};
