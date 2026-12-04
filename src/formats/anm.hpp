#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "../archive.hpp"
#include "../platform/gfx.hpp"
#include "anm_projection.hpp"

namespace th95::format {
struct AnmSprite {
    uint32_t id = 0;
    float u = 0, v = 0, w = 0, h = 0;
    std::size_t page = 0;
};
struct AnmInstruction {
    uint16_t opcode = 0, mask = 0;
    int16_t time = 0;
    uint32_t offset = 0;
    std::vector<uint8_t> args;
    int integer(std::size_t index) const;
    float number(std::size_t index) const;
};
// Version 4 ANM: linked entries, explicit offset tables and THTX payloads.
// Atlas packing is independent of the screen positions in animation scripts.
class AnmTexture {
public:
    bool load(Archive &archive, const std::string &name, IDirect3DDevice9 *device);
    bool loadData(const std::vector<uint8_t> &data, const std::string &name,
                  IDirect3DDevice9 *device);
    // '@' pages reference a runtime texture slot. Help changes title page 13
    // while retaining sprite 128's original UVs, dimensions and animation.
    bool bindExternalPage(std::size_t page, const AnmTexture *source,
                          std::size_t sourcePage = 0);
    bool bindExternalTexture(std::size_t page, const platform::Texture *source);
    const std::vector<AnmSprite> &sprites() const { return m_sprites; }
    const std::vector<AnmInstruction> *script(int id) const;
    // Retail 0x404B80 resolves a script by its index in the file's descriptor
    // table (*(this+4)+4*id), not by the id field stored in that descriptor.
    // Most ANMs use 0..N for both, but ascii.anm stores 0xFFFFFFFE/0xFFFFFFFF
    // in its two slots and CardInf starts slot 1 (sprite 110). -1 is a real
    // script id here, so absence has to be reported separately from the id.
    std::optional<int> scriptIdAt(std::size_t slot) const {
        if (slot >= m_scriptOrder.size()) return std::nullopt;
        return m_scriptOrder[slot];
    }
    const AnmSprite *sprite(int id) const;
    // Coverage audits enumerate every script in a resource without knowing
    // which ids the scene happens to start.
    std::vector<int> scriptIds() const {
        std::vector<int> ids;
        ids.reserve(m_scripts.size());
        for (const auto &entry : m_scripts) ids.push_back(entry.first);
        return ids;
    }
    bool setSpriteSize(int id,float width,float height);
    std::size_t pageCount() const { return m_pages.size(); }
    std::size_t scriptCount() const { return m_scripts.size(); }
    void draw(IDirect3DDevice9 *device, int spriteId, float x, float y,
              DWORD tint = 0xFFFFFFFF, float scaleX = 1, float scaleY = 1,
              float scrollU = 0, float scrollV = 0, bool additive = false,
              float rotation = 0, bool opaqueTexture = false,
              float pivotX = 0, float pivotY = 0) const;
    void drawProjected(IDirect3DDevice9 *device, int spriteId,
                       const AnmProjectedQuad &corners, DWORD tint, float scrollU,
                       float scrollV, bool additive, bool opaqueTexture) const;
    // Whole-page diagnostic quad. Help instead binds its texture to title
    // page 13 and draws sprite 128 through script 144.
    void drawPage(IDirect3DDevice9 *device, std::size_t page, float x, float y,
                  DWORD tint = 0xFFFFFFFF, float scaleX = 1, float scaleY = 1) const;
    int pageWidth(std::size_t page) const;
    int pageHeight(std::size_t page) const;
    IDirect3DTexture9 *pageTexture(std::size_t page) const;
private:
    struct Page {
        int width = 0, height = 0;
        platform::Texture texture;
        const AnmTexture *external = nullptr;
        const platform::Texture *externalTexture = nullptr;
        std::size_t externalPage = 0;
    };
    std::vector<Page> m_pages;
    std::vector<AnmSprite> m_sprites;
    std::map<int, std::vector<AnmInstruction>> m_scripts;
    std::vector<int> m_scriptOrder;
};
// Title subset of the original VM, retail routine. Unknown operations are logged.
class AnmAnimation {
public:
    // The retail start helper (0x43A0C0) executes the time-zero batch and
    // advances its clock using the current ANM scale, even during slow motion.
    bool start(const AnmTexture &file, int scriptId, float offsetX = 0, float offsetY = 0,
               uint32_t randomSeed = 1, bool advanceOnStart = true, float speed = 1.0f);
    // Animations owned by the gameplay VMs draw from the shared 16-bit stream
    // (word_4BE208) instead of a private seed: retail 0x43A600/0x43A1B0 only
    // use the per-object stream when the animation carries flag 0x40000000.
    void bindGlobalSeed(uint16_t *seed) { m_globalSeed = seed; }
    void interrupt(int label);
    // speed is the retail global ANM scale (the global dword holding 1.0).
    // Keeping it fractional lets slowed death/defeat effects interpolate on
    // every presented frame instead of waiting for an integer tick.
    void update(float speed = 1.0f);
    void draw(IDirect3DDevice9 *device, DWORD modulation = 0x80808080) const;
    // Same as draw() but ignores the page alpha channel.
    void drawOpaque(IDirect3DDevice9 *device, DWORD modulation = 0x80808080) const;
    void drawPixelAligned(IDirect3DDevice9 *device) const;
    void drawLegacyRaster(IDirect3DDevice9 *device) const;
    // Same legacy raster path with an extra modulation, used for the stage
    // background/declaration backdrops that the aim dimming also darkens.
    void drawLegacyRaster(IDirect3DDevice9 *device, DWORD modulation) const;
    // ANM 0x43/67 with its 4-bit mode field set to 0xA makes the retail VM
    // allocate a 31-particle ring (0x441710) on the animation object. Building
    // it consumes 65 signed-unit draws from the shared stream (two life speeds,
    // one spin seed, then a radius and a spin step per particle), and the
    // per-frame advance (0x441A10) draws nothing from the random stream. The
    // custom draw callback (0x441D70) submits a 33-vertex triangle fan.
    struct Burst {
        bool active = false;
        float lifeA = .5f, lifeB = .5f, lifeSpeed = 0, lifeSpeed2 = 0;
        std::array<float, 31> radius{};
        std::array<float, 31> spin{};
        std::array<std::array<float, 2>, 33> uv{};
    };
    const Burst &burst() const { return m_burst; }
    bool alive() const { return m_alive; }
    int layer() const { return m_layer; }
    int spriteId() const { return m_sprite; }
    int scriptId() const { return m_scriptId; }
    float scriptTime() const { return m_time; }
    uint16_t randomState() const { return uint16_t(m_rng); }
    int firstInteger() const { return m_intVariables[0]; }
    float x() const { return m_x + m_offsetX; }
    float y() const { return m_y + m_offsetY; }
    float z() const { return m_z; }
    bool visible() const { return m_alive && m_visible && m_enabled; }
    unsigned renderMode() const { return (m_flags >> 22) & 0xF; }
    int anchorX() const { return m_anchorX; }
    int anchorY() const { return m_anchorY; }
    bool additive() const { return m_additive; }
    DWORD color() const {
        return (DWORD(std::clamp(m_alpha,0.0f,255.0f))<<24)
             | (DWORD(std::clamp(m_rgb[0],0.0f,255.0f))<<16)
             | (DWORD(std::clamp(m_rgb[1],0.0f,255.0f))<<8)
             | DWORD(std::clamp(m_rgb[2],0.0f,255.0f));
    }
    float alpha() const { return m_alpha; }
    float rotation() const { return m_rotation; }
    float rotationX() const { return m_rotationX; }
    float rotationY() const { return m_rotationY; }
    float scrollU() const { return m_scrollU; }
    float scrollV() const { return m_scrollV; }
    void setSprite(int sprite) {m_sprite=sprite;}
    void setOffset(float x,float y) {m_offsetX=x;m_offsetY=y;}
    void setPosition(float x,float y) {m_x=x;m_y=y;}
    void setAdditive(bool additive) {m_additive=additive;}
    void setRenderMode(unsigned mode) {m_flags=(m_flags&~0x03C00000u)|((mode&0xFu)<<22);}
    void setScale(float x,float y) {m_scaleX=x;m_scaleY=y;}
    void setAlpha(float alpha) {m_alpha=alpha;}
    void animateAlpha(float alpha,int ticks) {tween(2,{{alpha,0,0}},ticks,0);}
    void cancelPositionTween() {m_tweens[0]={};}
    void setRotation(float angle) {m_rotation=angle;}
    void setRotation(float x,float y,float z) {m_rotationX=x;m_rotationY=y;m_rotation=z;}
    void setEnabled(bool enabled) {m_enabled=enabled;}
    void setInteger(int id,int value) {if(auto *v=intVariable(id))*v=value;}
    float scaleX() const {return m_scaleX;}
    float scaleY() const {return m_scaleY;}
    bool enabled() const {return m_enabled;}
    void animateColor(DWORD color,int ticks) {
        tween(1,{{float((color>>16)&255),float((color>>8)&255),float(color&255)}},ticks,0);
    }
    // Retail particles store their ARGB tint directly (bullet.anm object
    // +544) at creation; there is no tween for the target colour.
    void setColor(DWORD color) {
        m_rgb={{float((color>>16)&255),float((color>>8)&255),float(color&255)}};
    }
private:
    enum class RasterAlignment { Default, PixelAligned, RoundedEdges, Legacy };
    void drawInternal(IDirect3DDevice9 *device, DWORD modulation, bool opaqueTexture,
                      RasterAlignment alignment = RasterAlignment::Default,
                      const AnmViewport &viewport = {}) const;
    struct Tween {
        std::array<float, 3> from{}, to{};
        float duration = 0, elapsed = 0;
        int mode = 0;
    };
    float value(const AnmInstruction &instruction, std::size_t n);
    int intValue(const AnmInstruction &instruction, std::size_t n) const;
    int *intVariable(int id);
    uint32_t random();
    // Retail 0x41B4D0: the zero-extended 32-bit draw over 2^31 minus one, kept
    // at x87 width because its caller multiplies before storing to float.
    long double signedUnit();
    void startBurst();
    void advanceBurst();
    void tween(int channel, const std::array<float,3> &to, int duration, int mode);
    void advance(float speed, bool scriptTime=true);
    const AnmTexture *m_file = nullptr;
    const std::vector<AnmInstruction> *m_script = nullptr;
    std::size_t m_cursor = 0;
    int m_scriptId = 0, m_sprite = -1, m_layer = 0;
    float m_time = 0;
    int m_anchorX = 0, m_anchorY = 0, m_pending = 0;
    std::size_t m_returnCursor = 0;
    float m_returnTime = 0;
    float m_wait = 0;
    bool m_returnStopped = false, m_hasReturn = false, m_enabled = true;
    float m_x = 0, m_y = 0, m_z = 0, m_offsetX = 0, m_offsetY = 0;
    float m_rotationX = 0, m_rotationY = 0;
    float m_rotationVelocityX = 0, m_rotationVelocityY = 0;
    float m_scaleX = 1, m_scaleY = 1, m_rotation = 0, m_rotationVelocity = 0;
    float m_scrollU = 0, m_scrollV = 0, m_velocityU = 0, m_velocityV = 0;
    std::array<float,3> m_rgb{{255,255,255}};
    float m_alpha = 255;
    std::array<float,4> m_variables{};
    std::array<int,6> m_intVariables{};
    std::array<Tween,5> m_tweens;
    // Retain the render flags used by the retail VM even where the D3D9
    // sprite path does not currently consume the corresponding bit.
    uint32_t m_flags = 0;
    int m_vertexCount = 0;
    uint32_t m_rng = 1;
    uint16_t *m_globalSeed = nullptr;
    Burst m_burst;
    bool m_alive = false, m_visible = false, m_stopped = false, m_additive = false;
};
} // namespace th95::format
