#include "PPU2C02.h"
#include "Cartridge.h"

#include <cstring>

namespace {
// Системная палитра NES (RGB)
const uint32_t kSystemPalette[64] = {
    0x666666, 0x002A88, 0x1412A7, 0x3B00A4, 0x5C007E, 0x6E0040, 0x6C0600, 0x561D00,
    0x333500, 0x0B4800, 0x005200, 0x004F08, 0x00404D, 0x000000, 0x000000, 0x000000,
    0xADADAD, 0x155FD9, 0x4240FF, 0x7527FE, 0xA01ACC, 0xB71E7B, 0xB53120, 0x994E00,
    0x6B6D00, 0x388700, 0x0D9300, 0x008F32, 0x007C8D, 0x000000, 0x000000, 0x000000,
    0xFFFEFF, 0x64B0FF, 0x9290FF, 0xC676FF, 0xF36AFF, 0xFE6ECC, 0xFE8170, 0xEA9E22,
    0xBCBE00, 0x88D800, 0x5CE430, 0x45E082, 0x48CDDE, 0x4F4F4F, 0x000000, 0x000000,
    0xFFFEFF, 0xC0DFFF, 0xD3D2FF, 0xE8C8FF, 0xFBC2FF, 0xFEC4EA, 0xFECCC5, 0xF7D8A5,
    0xE4E594, 0xCFEF96, 0xBDF4AB, 0xB3F3CC, 0xB5EBF2, 0xB8B8B8, 0x000000, 0x000000
};

struct SpritePixel {
    uint8_t color;  // 1..3
    uint8_t pal;    // 0..3
    bool behind;
    bool zero;
    bool set;
};
} // namespace

void PPU2C02::reset() {
    ctrl_ = mask_ = status_ = 0;
    oamAddr_ = dataBuffer_ = openBus_ = 0;
    v_ = t_ = 0;
    fineX_ = 0;
    w_ = false;
    scanline_ = 0;
    cycle_ = 0;
    sprite0HitX_ = -1;
    frameComplete = false;
    nmiRequest = false;
}

// ---------------------------------------------------------------------------
// Память PPU
// ---------------------------------------------------------------------------
uint16_t PPU2C02::nametableIndex(uint16_t addr) const {
    uint16_t a = static_cast<uint16_t>((addr - 0x2000) & 0x0FFF);
    unsigned table = a >> 10;
    uint16_t off = a & 0x03FF;
    switch (cart_->mirror()) {
    case Cartridge::Mirror::Horizontal: table >>= 1; break;   // 0,0,1,1
    case Cartridge::Mirror::Vertical:   table &= 1;  break;   // 0,1,0,1
    case Cartridge::Mirror::FourScreen: break;
    }
    return static_cast<uint16_t>(table * 0x400 + off);
}

uint8_t PPU2C02::paletteIndex(uint16_t addr) {
    uint8_t i = addr & 0x1F;
    if ((i & 0x13) == 0x10) i &= static_cast<uint8_t>(~0x10); // $3F10/14/18/1C -> $3F00/04/08/0C
    return i;
}

uint8_t PPU2C02::ppuRead(uint16_t addr) const {
    addr &= 0x3FFF;
    if (addr < 0x2000) return cart_->ppuRead(addr);
    if (addr < 0x3F00) return vram_[nametableIndex(addr)];
    return palette_[paletteIndex(addr)];
}

void PPU2C02::ppuWrite(uint16_t addr, uint8_t v) {
    addr &= 0x3FFF;
    if (addr < 0x2000) cart_->ppuWrite(addr, v);
    else if (addr < 0x3F00) vram_[nametableIndex(addr)] = v;
    else palette_[paletteIndex(addr)] = v;
}

// ---------------------------------------------------------------------------
// Регистры $2000-$2007
// ---------------------------------------------------------------------------
uint8_t PPU2C02::cpuRead(uint16_t reg) {
    switch (reg & 7) {
    case 2: {
        uint8_t r = static_cast<uint8_t>((status_ & 0xE0) | (openBus_ & 0x1F));
        status_ &= static_cast<uint8_t>(~0x80);
        w_ = false;
        openBus_ = r;
        return r;
    }
    case 4: {
        uint8_t r = oam_[oamAddr_];
        if ((oamAddr_ & 3) == 2) r &= 0xE3;
        openBus_ = r;
        return r;
    }
    case 7: {
        uint16_t a = v_ & 0x3FFF;
        uint8_t r;
        if (a >= 0x3F00) {
            r = palette_[paletteIndex(a)];
            dataBuffer_ = ppuRead(static_cast<uint16_t>(a - 0x1000));
        } else {
            r = dataBuffer_;
            dataBuffer_ = ppuRead(a);
        }
        v_ = static_cast<uint16_t>(v_ + ((ctrl_ & 0x04) ? 32 : 1));
        openBus_ = r;
        return r;
    }
    default:
        return openBus_;
    }
}

void PPU2C02::cpuWrite(uint16_t reg, uint8_t val) {
    openBus_ = val;
    switch (reg & 7) {
    case 0: {
        uint8_t old = ctrl_;
        ctrl_ = val;
        t_ = static_cast<uint16_t>((t_ & ~0x0C00) | ((val & 3) << 10));
        if (!(old & 0x80) && (val & 0x80) && (status_ & 0x80)) nmiRequest = true;
        break;
    }
    case 1: mask_ = val; break;
    case 3: oamAddr_ = val; break;
    case 4: oam_[oamAddr_++] = val; break;
    case 5:
        if (!w_) {
            t_ = static_cast<uint16_t>((t_ & ~0x001F) | (val >> 3));
            fineX_ = val & 7;
        } else {
            t_ = static_cast<uint16_t>((t_ & ~0x73E0) | ((val & 7) << 12) | ((val & 0xF8) << 2));
        }
        w_ = !w_;
        break;
    case 6:
        if (!w_) {
            t_ = static_cast<uint16_t>((t_ & 0x00FF) | ((val & 0x3F) << 8));
        } else {
            t_ = static_cast<uint16_t>((t_ & 0xFF00) | val);
            v_ = t_;
        }
        w_ = !w_;
        break;
    case 7:
        ppuWrite(v_, val);
        v_ = static_cast<uint16_t>(v_ + ((ctrl_ & 0x04) ? 32 : 1));
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// Скроллинг (регистры loopy)
// ---------------------------------------------------------------------------
void PPU2C02::incrementY() {
    if ((v_ & 0x7000) != 0x7000) {
        v_ = static_cast<uint16_t>(v_ + 0x1000);
    } else {
        v_ &= static_cast<uint16_t>(~0x7000);
        int y = (v_ & 0x03E0) >> 5;
        if (y == 29) { y = 0; v_ ^= 0x0800; }
        else if (y == 31) { y = 0; }
        else { y++; }
        v_ = static_cast<uint16_t>((v_ & ~0x03E0) | (y << 5));
    }
}

void PPU2C02::copyHorizontal() { v_ = static_cast<uint16_t>((v_ & ~0x041F) | (t_ & 0x041F)); }
void PPU2C02::copyVertical()   { v_ = static_cast<uint16_t>((v_ & ~0x7BE0) | (t_ & 0x7BE0)); }

// ---------------------------------------------------------------------------
// Рендер одной строки: фон + спрайты
// ---------------------------------------------------------------------------
void PPU2C02::renderScanline(int y) {
    const bool showBg  = (mask_ & 0x08) != 0;
    const bool showSpr = (mask_ & 0x10) != 0;
    const uint8_t colorMask = (mask_ & 0x01) ? 0x30 : 0x3F; // grayscale
    uint32_t* out = &frame_[y * WIDTH];

    if (!showBg && !showSpr) {
        uint32_t c = 0xFF000000u | kSystemPalette[palette_[0] & colorMask];
        for (int x = 0; x < WIDTH; x++) out[x] = c;
        return;
    }

    uint8_t bgPix[WIDTH];
    uint8_t bgPal[WIDTH];
    std::memset(bgPix, 0, sizeof(bgPix));
    std::memset(bgPal, 0, sizeof(bgPal));

    // --- фон: 33 тайла по горизонтали (из-за fine X) ---
    if (showBg) {
        uint16_t vv = v_;
        const int fineY = (vv >> 12) & 7;
        const uint16_t patBase = (ctrl_ & 0x10) ? 0x1000 : 0x0000;
        for (int tile = 0; tile < 33; tile++) {
            uint8_t tileId = ppuRead(static_cast<uint16_t>(0x2000 | (vv & 0x0FFF)));
            uint8_t attr   = ppuRead(static_cast<uint16_t>(0x23C0 | (vv & 0x0C00) | ((vv >> 4) & 0x38) | ((vv >> 2) & 0x07)));
            int shift = ((vv >> 4) & 4) | (vv & 2);
            uint8_t pal = (attr >> shift) & 3;
            uint16_t a = static_cast<uint16_t>(patBase + tileId * 16 + fineY);
            uint8_t lo = ppuRead(a);
            uint8_t hi = ppuRead(static_cast<uint16_t>(a + 8));
            for (int b = 0; b < 8; b++) {
                int x = tile * 8 + b - fineX_;
                if (x < 0 || x >= WIDTH) continue;
                int bit = 7 - b;
                bgPix[x] = static_cast<uint8_t>((((hi >> bit) & 1) << 1) | ((lo >> bit) & 1));
                bgPal[x] = pal;
            }
            if ((vv & 0x001F) == 31) { vv &= static_cast<uint16_t>(~0x001F); vv ^= 0x0400; }
            else vv++;
        }
    }

    // --- спрайты ---
    SpritePixel spr[WIDTH];
    std::memset(spr, 0, sizeof(spr));
    if (showSpr) {
        const int h = (ctrl_ & 0x20) ? 16 : 8;
        int count = 0;
        for (int i = 0; i < 64; i++) {
            int sy = oam_[i * 4];
            int row = y - (sy + 1);
            if (row < 0 || row >= h) continue;
            if (++count > 8) { status_ |= 0x20; break; }

            uint8_t tile = oam_[i * 4 + 1];
            uint8_t attr = oam_[i * 4 + 2];
            int sx = oam_[i * 4 + 3];
            bool flipV = (attr & 0x80) != 0;
            bool flipH = (attr & 0x40) != 0;
            if (flipV) row = h - 1 - row;

            uint16_t addr;
            if (h == 8) {
                addr = static_cast<uint16_t>(((ctrl_ & 0x08) ? 0x1000 : 0) + tile * 16 + row);
            } else {
                addr = static_cast<uint16_t>(((tile & 1) ? 0x1000 : 0) + ((tile & 0xFE) + (row >= 8 ? 1 : 0)) * 16 + (row & 7));
            }
            uint8_t lo = ppuRead(addr);
            uint8_t hi = ppuRead(static_cast<uint16_t>(addr + 8));
            for (int b = 0; b < 8; b++) {
                int bit = flipH ? b : 7 - b;
                uint8_t px = static_cast<uint8_t>((((hi >> bit) & 1) << 1) | ((lo >> bit) & 1));
                if (!px) continue;
                int x = sx + b;
                if (x >= WIDTH || spr[x].set) continue;
                spr[x].set = true;
                spr[x].color = px;
                spr[x].pal = attr & 3;
                spr[x].behind = (attr & 0x20) != 0;
                spr[x].zero = (i == 0);
            }
        }
    }

    // --- композиция ---
    for (int x = 0; x < WIDTH; x++) {
        bool bgOn  = showBg  && (x >= 8 || (mask_ & 0x02));
        bool sprOn = showSpr && (x >= 8 || (mask_ & 0x04));
        uint8_t bp = bgOn ? bgPix[x] : 0;
        const SpritePixel& sp = spr[x];
        bool spOpaque = sprOn && sp.set;

        if (spOpaque && sp.zero && bp && x != 255 && sprite0HitX_ < 0 && showBg && showSpr)
            sprite0HitX_ = x;

        uint8_t idx;
        if (spOpaque && (!bp || !sp.behind))
            idx = palette_[0x10 | (sp.pal << 2) | sp.color];
        else if (bp)
            idx = palette_[(bgPal[x] << 2) | bp];
        else
            idx = palette_[0];
        out[x] = 0xFF000000u | kSystemPalette[idx & colorMask];
    }
}

// ---------------------------------------------------------------------------
// Такт PPU
// ---------------------------------------------------------------------------
void PPU2C02::tick() {
    if (cycle_ == 0) sprite0HitX_ = -1;

    if (scanline_ < 240) {
        if (cycle_ == 0) renderScanline(scanline_);
        if (sprite0HitX_ >= 0 && cycle_ == sprite0HitX_ + 1) status_ |= 0x40;
        if (renderingEnabled()) {
            if (cycle_ == 256) incrementY();
            else if (cycle_ == 257) copyHorizontal();
        }
    } else if (scanline_ == 241) {
        if (cycle_ == 1) {
            status_ |= 0x80;
            if (ctrl_ & 0x80) nmiRequest = true;
            frameComplete = true;
        }
    } else if (scanline_ == 261) {
        if (cycle_ == 1) status_ &= static_cast<uint8_t>(~0xE0);
        if (renderingEnabled()) {
            if (cycle_ == 257) copyHorizontal();
            if (cycle_ >= 280 && cycle_ <= 304) copyVertical();
        }
    }

    if (++cycle_ > 340) {
        cycle_ = 0;
        if (++scanline_ > 261) scanline_ = 0;
    }
}
