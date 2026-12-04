#include "platform/gfx.hpp"
#include <emscripten.h>

namespace th95::platform {
bool Texture::fromText(IDirect3DDevice9 *device,const std::wstring &text,int height,DWORD color){
    return fromGameTextRows(device,{std::string(text.begin(),text.end())},color,932,height,height+2,32,2*height);
}
EM_JS(int, rasterizeRows, (const char **rows, const int *lengths, int count, unsigned page,
    unsigned color, int size, int step, int height, int align, int underline, int center, uint8_t *pixels), {
    const canvas = document.createElement('canvas');
    canvas.width = 512; canvas.height = height;
    const ctx = canvas.getContext('2d');
    if (!ctx) return 0;
    const decoder = new TextDecoder(page === 936 ? 'gbk' : 'shift_jis');
    ctx.font = 'bold ' + size + 'px sans-serif'; ctx.textBaseline = 'top';
    ctx.fillStyle = 'rgb(' + (color & 255) + ',' + ((color >>> 8) & 255) + ',' + ((color >>> 16) & 255) + ')';
    ctx.shadowColor = 'black'; ctx.shadowOffsetX = ctx.shadowOffsetY = 1;
    for (let index = 0; index < count; ++index) {
        const start = HEAPU32[(rows >>> 2) + index];
        const text = decoder.decode(HEAPU8.subarray(start, start + HEAP32[(lengths >>> 2) + index]));
        const width = ctx.measureText(text).width;
        const left = center ? (align-width)/2 : align ? align-width : 0;
        ctx.fillText(text, left, index*step);
        if (underline) ctx.fillRect(left, index*step + size, width, 1);
    }
    const data = ctx.getImageData(0,0,512,height).data;
    for (let pos=0; pos<data.length; pos+=4) {
        const red=data[pos]; data[pos]=data[pos+2]; data[pos+2]=red;
    }
    HEAPU8.set(data, pixels); return 1;
});

bool Texture::fromGameTextRows(IDirect3DDevice9 *device, const std::vector<std::string> &lines,
    COLORREF color, unsigned page, int textHeight, int step, int height, int fontHeight,
    int align, bool underline, bool center) {
    if (height <= 0 || step < textHeight || fontHeight <= 0) return false;
    std::vector<const char*> rows;
    std::vector<int> lengths;
    for (const auto &line : lines) { rows.push_back(line.data()); lengths.push_back(line.size()); }
    std::vector<uint8_t> pixels(512 * height * 4);
    return rasterizeRows(rows.data(), lengths.data(), rows.size(), page, color, fontHeight/2,
        step, height, align, underline, center, pixels.data()) && fromPixels(device, pixels.data(), 512, height);
}

bool Texture::fromGameTextAtlas(IDirect3DDevice9 *device, const std::array<std::string,3> &lines,
    COLORREF color, unsigned page, int height) {
    return fromGameTextRows(device, {lines.begin(),lines.end()}, color, page, height, 24, 256, 2*(height-1));
}
}
