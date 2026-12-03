#pragma once
#include <cstdint>

class Cartridge;

// Видеопроцессор 2C02: построчный рендер фона и 64 спрайтов в буфер 256x240 (ARGB8888)
class PPU2C02 {
public:
    static constexpr int WIDTH = 256;
    static constexpr int HEIGHT = 240;

    void connect(Cartridge* cart) { cart_ = cart; }
    void reset();

    // Один такт PPU (3 такта PPU = 1 такт CPU)
    void tick();

    uint8_t cpuRead(uint16_t reg);              // reg: 0..7 ($2000-$2007)
    void    cpuWrite(uint16_t reg, uint8_t v);
    void    dmaWrite(uint8_t index, uint8_t v) { oam_[static_cast<uint8_t>(oamAddr_ + index)] = v; }

    const uint32_t* frameBuffer() const { return frame_; }

    bool frameComplete = false; // выставляется в начале VBlank
    bool nmiRequest    = false; // запрос NMI для CPU

private:
    uint8_t  ppuRead(uint16_t addr) const;
    void     ppuWrite(uint16_t addr, uint8_t v);
    uint16_t nametableIndex(uint16_t addr) const;
    static uint8_t paletteIndex(uint16_t addr);

    void renderScanline(int y);
    void incrementY();
    void copyHorizontal();
    void copyVertical();
    bool renderingEnabled() const { return (mask_ & 0x18) != 0; }

    Cartridge* cart_ = nullptr;

    uint8_t vram_[4096] = {};
    uint8_t palette_[32] = {};
    uint8_t oam_[256] = {};

    uint8_t  ctrl_ = 0, mask_ = 0, status_ = 0;
    uint8_t  oamAddr_ = 0;
    uint8_t  dataBuffer_ = 0;
    uint8_t  openBus_ = 0;
    uint16_t v_ = 0, t_ = 0;
    uint8_t  fineX_ = 0;
    bool     w_ = false;

    int scanline_ = 0;
    int cycle_ = 0;
    int sprite0HitX_ = -1;

    uint32_t frame_[WIDTH * HEIGHT] = {};
};
