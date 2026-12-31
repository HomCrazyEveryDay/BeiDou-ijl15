#pragma once
#include "MixedDyeResources.h"
#include <array>

// Buff art is read-only. Compose 20px status cells into a new transparent
// world-space canvas only when the visible set (or a private corner) changes.
namespace MobStatusCanvas {
using namespace MixedDyeResources;
constexpr int Size = 20, Gap = 1, Limit = 4;
constexpr int Poison = -1, Imprint = -2, Frost = -3;
constexpr unsigned PoisonFlag = 1, ImprintFlag = 2, ParalyzeFlag = 4;
constexpr int MaxSkills = 32;
using Icon = std::array<unsigned, Size * Size>;
using ArtCache = std::map<int, Icon>;

struct Layout {
    std::array<int, Limit> ids{};
    int cells = 0, more = 0;
    unsigned corners = 0;
    int width() const { return cells ? cells * (Size + Gap) - Gap : 0; }
    bool operator==(const Layout& other) const {
        return ids == other.ids && cells == other.cells && more == other.more && corners == other.corners;
    }
};
inline Layout Arrange(unsigned flags, const int* skills, int count, bool frost, bool ownPoison, bool pursuit) {
    Layout out;
    auto add = [&](int id, bool mine) {
        if (out.cells < Limit) {
            out.ids[out.cells] = id;
            if (mine) out.corners |= 1u << out.cells;
        }
        ++out.cells;
    };
    if (flags & PoisonFlag) add(Poison, ownPoison && (flags & ParalyzeFlag));
    if (flags & ImprintFlag) add(Imprint, pursuit);
    if (frost) add(Frost, false);
    for (int i = 0; i < count; ++i) add(skills[i], false);
    if (out.cells > Limit) {
        out.more = out.cells - (Limit - 1);
        out.cells = Limit;
        out.ids[Limit - 1] = 0;
    }
    return out;
}

inline unsigned Shade(unsigned a, unsigned b, unsigned weight) {
    unsigned rgb = 0xff000000;
    for (int shift : {0, 8, 16})
        rgb |= ((((a >> shift) & 255) * (255-weight) + ((b >> shift) & 255) * weight + 127) / 255) << shift;
    return rgb;
}

inline Icon Frame(int id) {
    struct Palette { unsigned edge, top, bottom; };
    const Palette p = id == Poison ? Palette{0xb2fa52,0x354b15,0x11210d}
        : id == Imprint ? Palette{0xca91ff,0x452468,0x1d0c39}
        : id == Frost ? Palette{0x64e3ff,0x134563,0x0a1933}
        : Palette{0xe3eaf4,0x3c4456,0x161d2c};
    Icon result{};
    for (int y = 0; y < Size; ++y) for (int x = 0; x < Size; ++x) {
        const int dx = (std::min)(x, Size - 1 - x), dy = (std::min)(y, Size - 1 - y);
        const int depth = (std::min)((std::min)(dx,dy), dx + dy - 3);
        if (depth < 0) continue;
        const unsigned color = depth == 0 ? 0x060813 : depth == 1 ? p.edge : y < 10 || y == 17 ? p.top : p.bottom;
        result[y*Size+x] = 0xff000000u | (y == 1 && x >= 4 && x <= 10 ? 0xeefaff : color);
    }
    return result;
}

inline std::wstring Path(int id) {
    if (id == Poison) return L"Skill/210.img/skill/2101005/icon";
    if (id == Imprint) return L"Skill/2216.img/skill/22161002/mob/0";
    if (id == Frost) return L"Skill/221.img/skill/2211002/hit/0/2";
    return L"Skill/" + std::to_wstring(id / 10000) + L".img/skill/" + std::to_wstring(id) + L"/icon";
}

// Keep the toxin spores and the central rune, leaving the original white tile
// and animated outer halo out of the small icon.
inline unsigned Sample(int id, unsigned color, int x, int y) {
    if (id != Poison && id != Imprint) return color;
    int r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
    if (id == Poison) {
        if (g <= b + 10 && (r >= 26 || b >= 26 || g >= 26)) return 0;
    } else {
        if (x < 19 || x > 32 || y < 45 - x || y > 60 - x) return 0;
    }
    unsigned l = (r*77 + g*150 + b*29) / 256;
    unsigned middle = id == Poison ? 0x98f839 : 0xe689ff;
    return l < 113 ? Shade(id == Poison ? 0x2a5612 : 0x4715aa, middle, l*255/113)
                   : Shade(middle, 0xffffff, (l-113)*255/142);
}

inline Icon Rasterize(int id, void* source) {
    Icon result = Frame(id);
    const int w = Int(source,0x40), h = Int(source,0x48);
    if (w <= 0 || h <= 0 || w > 256 || h > 256) throw E_INVALIDARG;
    RECT crop{0,0,w,h};
    if (id == Poison && w == 32 && h == 32) crop = {3,3,29,29};
    if (id == Imprint && w == 52 && h == 50) crop = {17,12,35,39};
    const int width = id == Imprint ? 12 : 16;
    for (int y = 0; y < 16; ++y) for (int x = 0; x < width; ++x) {
        int r=0, g=0, b=0, alpha=0;
        for (int sy = 0; sy < 3; ++sy) for (int sx = 0; sx < 3; ++sx) {
            int u = crop.left + (6*x+2*sx+1)*(crop.right-crop.left)/(6*width);
            int v = crop.top + (6*y+2*sy+1)*(crop.bottom-crop.top)/96;
            auto color = Sample(id, Pixel(source,u,v,w,h), u, v);
            int a = color >> 24;
            alpha += a;
            r += ((color>>16)&255)*a; g += ((color>>8)&255)*a; b += (color&255)*a;
        }
        if (!alpha) continue;
        auto& target = result[(y+2)*Size + (Size-width)/2 + x];
        target = Shade(target, (r/alpha<<16) | (g/alpha<<8) | (b/alpha), alpha/9);
    }
    if (id == Imprint) {
        for (int y : {7,11,15}) for (int x=0; x<7; ++x)
            result[(y-x/2)*Size+7+x] = 0xfffaeaff;
    }
    return result;
}

inline void DrawNumber(Icon& icon, int count) {
    // 3x5 pixel digits, sized to keep +10..+31 inside the same cell.
    static const unsigned digits[] = {0x7b6f,0x2492,0x73e7,0x73cf,0x5bc9,0x79cf,0x79ef,0x7249,0x7bef,0x7bcf};
    const int scale = count >= 10 ? 1 : 2;
    int left = count >= 10 ? 4 : 3;
    auto draw = [&](unsigned bits) {
        for (int y=0; y<5*scale; ++y) for (int x=0; x<3*scale; ++x)
            if (bits & (1u << (14-3*(y/scale)-x/scale)))
                icon[(y+(Size-5*scale)/2)*Size+left+x] = 0xffffffff;
        left += 4*scale;
    };
    draw(0x05d0);
    if (count >= 10) draw(digits[count/10]);
    draw(digits[count%10]);
}

inline Icon Cell(const Layout& layout, int i, ArtCache& cache) {
    const int id = layout.ids[i];
    if (!id) {
        Icon more = Frame(0);
        DrawNumber(more, layout.more);
        return more;
    }
    auto it = cache.find(id);
    if (it == cache.end()) {
        auto source = ReadCanvas(0x00BF14E8, Path(id).c_str());
        if (!source.p) {
            // Unknown legacy art must never hide the other cells or impersonate a known skill.
            auto placeholder = Frame(0);
            for (int y = 4; y <= 15; ++y) if (y != 12 && y != 13)
                placeholder[y*Size+9] = placeholder[y*Size+10] = 0xffffffff;
            return placeholder;
        }
        it = cache.emplace(id, Rasterize(id, source.p)).first;
    }
    Icon art = it->second;
    if (layout.corners & (1u<<i)) {
        for (int y=11; y<Size; ++y) for (int x=30-y; x<Size; ++x)
            art[y*Size+x] = x == 19 || y == 19 || x+y<31 ? 0xff412005 : x+y==32 ? 0xfffff6a2 : 0xffffcf29;
    }
    return art;
}

inline Object Compose(Factory factory, const Layout& layout, ArtCache& cache) {
    if (!factory || !layout.cells || layout.cells > Limit) throw E_INVALIDARG;
    const int Width = layout.width(), Height = Size;
    unsigned pixels[Size * (Size + Gap) * Limit]{};
    for (int i=0; i<layout.cells; ++i) {
        auto art = Cell(layout, i, cache);
        for (int y=0; y<Size; ++y)
            std::memcpy(pixels + y*Width + i*(Size+Gap), art.data() + y*Size, Size*4);
    }
    auto canvas = New(factory, L"Canvas", CanvasIID());
    using Create = HRESULT(__stdcall*)(void*, int, int, VARIANT, VARIANT);
    Check(Method<Create>(canvas.p, 0x2c)(canvas.p, Width, Height, Integer(0), Integer(2)));
    Check(Method<HRESULT(__stdcall*)(void*, LONG)>(canvas.p, 0x54)(canvas.p, 2));
    const int tw = Int(canvas.p, 0x38), th = Int(canvas.p, 0x3c);
    if (tw < 1 || th < 1) throw E_INVALIDARG;
    for (int y = 0; y < Height; y += th) for (int x = 0; x < Width; x += tw) {
        Object raw;
        Check(Method<HRESULT(__stdcall*)(void*, int, int, void**)>(canvas.p, 0x34)(canvas.p, x, y, &raw.p));
        if (!raw.p) throw E_POINTER;
        LONG pitch = 0;
        Value address;
        Check(Method<HRESULT(__stdcall*)(void*, LONG*, VARIANT*)>(raw.p, 0x1c)(raw.p, &pitch, &address.v));
        struct Unlock {
            void* p; RECT r;
            ~Unlock() { Method<HRESULT(__stdcall*)(void*, RECT*)>(p, 0x20)(p, &r); }
        } unlock{raw.p, {0, 0, (std::min)(tw, Width-x), (std::min)(th, Height-y)}};
        if (address.v.vt != (VT_BYREF | VT_UI4) || !address.v.byref || pitch < 4 * unlock.r.right || pitch > 16384)
            throw E_INVALIDARG;
        for (int row = 0; row < unlock.r.bottom; ++row)
            std::memcpy(static_cast<char*>(address.v.byref) + row * pitch,
                pixels + (y + row) * Width + x, unlock.r.right * 4);
    }
    return canvas;
}
}
