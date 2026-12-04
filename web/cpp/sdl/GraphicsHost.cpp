#include "platform/gfx.hpp"
#include <cmath>
#include <cstdio>

namespace {
GLuint compile(GLenum type, const char *source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char error[512]{};
    glGetShaderInfoLog(shader, sizeof(error), nullptr, error);
    std::fprintf(stderr, "title shader: %s\n", error);
    glDeleteShader(shader);
    return 0;
}
}

bool IDirect3DDevice9::init() {
    const auto vertex = compile(GL_VERTEX_SHADER, R"(#version 300 es
layout(location=0) in vec4 geometry;
layout(location=1) in vec4 rgba;
layout(location=2) in vec3 depthWeightFog;
uniform vec4 viewportRect; uniform float orientation; uniform bool worldSpace;
out vec2 uv; out vec4 tint; out float fog;
void main(){vec2 pos=worldSpace?geometry.xy:((geometry.xy-viewportRect.xy)/viewportRect.zw*2.-1.)*vec2(1.,-1.);
 gl_Position=vec4(pos.x,pos.y*orientation,worldSpace?depthWeightFog.x:0.,worldSpace?depthWeightFog.y:1.);
 uv=geometry.zw;tint=rgba;fog=depthWeightFog.z;})");
    const auto fragment = compile(GL_FRAGMENT_SHADER, R"(#version 300 es
precision highp float;
in vec2 uv; in vec4 tint; in float fog; uniform vec3 fogRgb; out vec4 color;
uniform sampler2D atlas; uniform bool opaque;
void main(){vec4 texel=texture(atlas,uv);color=vec4(mix(texel.rgb*tint.rgb,fogRgb,fog),(opaque?1.:texel.a)*tint.a);})");
    if (vertex && fragment) {
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
    }
    if (vertex) glDeleteShader(vertex);
    if (fragment) glDeleteShader(fragment);
    GLint linked = 0;
    if (program) glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) { shutdown(); return false; }
    glUseProgram(program);
    opaque = glGetUniformLocation(program, "opaque");
    viewportUniform=glGetUniformLocation(program,"viewportRect"); orientation=glGetUniformLocation(program,"orientation");
    worldSpace=glGetUniformLocation(program,"worldSpace"); fogRgb=glGetUniformLocation(program,"fogRgb");
    SetViewport(&viewport);
    glGenTextures(1,&white); glBindTexture(GL_TEXTURE_2D,white);
    const DWORD solid=0xffffffff;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&solid);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 20, nullptr);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 20, reinterpret_cast<void*>(16));
    glEnable(GL_BLEND);
    return true;
}

void IDirect3DDevice9::shutdown() {
    if (white) glDeleteTextures(1,&white);
    if (buffer) glDeleteBuffers(1, &buffer);
    if (program) glDeleteProgram(program);
    buffer = program = 0;
}

namespace th95::platform {
Texture::~Texture() { if (m_texture) m_texture->Release(); }

bool Texture::fromPixels(IDirect3DDevice9 *, const void *pixels, int width, int height) {
    std::vector<uint8_t> rgba(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + size_t(width)*height*4);
    for (size_t offset=0; offset<rgba.size(); offset+=4) std::swap(rgba[offset], rgba[offset+2]);
    if (m_texture) m_texture->Release();
    m_texture = new IDirect3DTexture9;
    glGenTextures(1, &m_texture->handle);
    glBindTexture(GL_TEXTURE_2D, m_texture->handle);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    m_width = width; m_height = height;
    return glGetError() == GL_NO_ERROR;
}

namespace {
struct Vertex { TriangleVertex geometry; uint8_t red, green, blue, alpha; };
static_assert(sizeof(Vertex)==20);
void submit(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, const TriangleVertex *vertices,
            int count, GLenum mode, DWORD first, DWORD rest, bool additive, bool opaque, float pixelOffset, GLenum filter=GL_LINEAR) {
    if (count < 3) return;
    static std::vector<Vertex> stream;
    stream.resize(count);
    for (int index=0; index<count; ++index) {
        const DWORD color = index ? rest : first;
        stream[index] = {vertices[index], uint8_t(color>>16),uint8_t(color>>8),uint8_t(color),uint8_t(color>>24)};
        stream[index].geometry.x += pixelOffset;
        stream[index].geometry.y += pixelOffset;
    }
    glUniform1i(device->opaque, opaque);
    glUniform1i(device->worldSpace,0);
    glDisableVertexAttribArray(2); glVertexAttrib3f(2,0,1,0);
    glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,20,nullptr);
    glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,20,reinterpret_cast<void*>(16));
    glBindTexture(GL_TEXTURE_2D, texture?texture->handle:device->white);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
    glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    glBufferData(GL_ARRAY_BUFFER, stream.size()*sizeof(Vertex), stream.data(), GL_STREAM_DRAW);
    glDrawArrays(mode, 0, count);
}
}

void drawQuadVertices(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, const TriangleVertex *vertices, DWORD tint, bool add, bool opaque) {
    submit(device,texture,vertices,4,GL_TRIANGLE_STRIP,tint,tint,add,opaque,0.5f);
}
void drawTriangleStrip(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, const TriangleVertex *vertices, int count, DWORD tint, bool add) {
    submit(device,texture,vertices,count,GL_TRIANGLE_STRIP,tint,tint,add,false,0.5f);
}
void drawTriangleFan(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, const TriangleVertex *vertices, int count, DWORD center, DWORD rim, bool add) {
    submit(device,texture,vertices,count,GL_TRIANGLE_FAN,center,rim,add,false,0.5f);
}
void drawQuadAbout(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, float left,float top,float width,float height,
                   float px,float py,float angle,DWORD tint,float u0,float v0,float u1,float v1,bool add,bool opaque,D3DTEXTUREFILTERTYPE filter) {
    TriangleVertex quad[]={{left,top,u0,v0},{left+width,top,u1,v0},{left,top+height,u0,v1},{left+width,top+height,u1,v1}};
    const float cosine=std::cos(angle), sine=std::sin(angle);
    for (auto &vertex:quad) {
        const float dx=vertex.x-px, dy=vertex.y-py;
        vertex.x=px+dx*cosine-dy*sine; vertex.y=py+dx*sine+dy*cosine;
    }
    submit(device,texture,quad,4,GL_TRIANGLE_STRIP,tint,tint,add,opaque,0.0f,filter==D3DTEXF_POINT?GL_NEAREST:GL_LINEAR);
}
void drawQuadSegment(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, float left,float top,float right,float bottom,
                     float px,float py,float angle,DWORD tint,float u0,float v0,float u1,float v1,bool add) {
    drawQuadAbout(device,texture,left,top,right-left,bottom-top,px,py,angle,tint,u0,v0,u1,v1,add,false,D3DTEXF_LINEAR);
}
void drawQuad(IDirect3DDevice9 *device, IDirect3DTexture9 *texture,float left,float top,float width,float height,DWORD tint,
              float u0,float v0,float u1,float v1,bool add,float angle,bool opaque,D3DTEXTUREFILTERTYPE filter) {
    drawQuadAbout(device,texture,left,top,width,height,left+width/2,top+height/2,angle,tint,u0,v0,u1,v1,add,opaque,filter);
}
}
