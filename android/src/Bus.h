#pragma once
#include <cstdint>
#include "Controller.h"

class Cartridge;
class PPU2C02;
class APU2A03;

// Шина CPU: 64 КБ адресного пространства
class Bus {
public:
    void connect(Cartridge* cart, PPU2C02* ppu, APU2A03* apu) { cart_ = cart; ppu_ = ppu; apu_ = apu; }
    void reset();

    uint8_t read(uint16_t addr);
    void    write(uint16_t addr, uint8_t value);

    // Такты, на которые CPU замирает из-за DMA (спрайты, DMC)
    void addStall(int cycles) { stall_ += cycles; }
    int  takeStall() { int s = stall_; stall_ = 0; return s; }

    Controller pad[2];

private:
    uint8_t    ram_[2048] = {};
    Cartridge* cart_ = nullptr;
    PPU2C02*   ppu_  = nullptr;
    APU2A03*   apu_  = nullptr;
    int        stall_ = 0;
};
