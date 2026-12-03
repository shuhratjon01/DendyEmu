#include "Bus.h"
#include "APU2A03.h"
#include "Cartridge.h"
#include "PPU2C02.h"

#include <cstring>

void Bus::reset() {
    std::memset(ram_, 0, sizeof(ram_));
    stall_ = 0;
}

uint8_t Bus::read(uint16_t addr) {
    if (addr < 0x2000) return ram_[addr & 0x07FF];
    if (addr < 0x4000) return ppu_->cpuRead(addr & 7);
    if (addr == 0x4015) return apu_->cpuRead(addr);
    if (addr == 0x4016) return static_cast<uint8_t>((pad[0].read() & 1) | 0x40);
    if (addr == 0x4017) return static_cast<uint8_t>((pad[1].read() & 1) | 0x40);
    if (addr >= 0x6000) return cart_->cpuRead(addr);
    return 0;
}

void Bus::write(uint16_t addr, uint8_t value) {
    if (addr < 0x2000) {
        ram_[addr & 0x07FF] = value;
    } else if (addr < 0x4000) {
        ppu_->cpuWrite(addr & 7, value);
    } else if (addr <= 0x4013 || addr == 0x4015 || addr == 0x4017) {
        apu_->cpuWrite(addr, value);   // $4000-$4013, $4015, $4017
    } else if (addr == 0x4014) {
        // OAM DMA: копируем страницу $XX00-$XXFF в OAM
        uint16_t base = static_cast<uint16_t>(value << 8);
        for (int i = 0; i < 256; i++) ppu_->dmaWrite(static_cast<uint8_t>(i), read(static_cast<uint16_t>(base + i)));
        stall_ += 513;
    } else if (addr == 0x4016) {
        pad[0].write(value);
        pad[1].write(value);
    } else if (addr >= 0x6000) {
        cart_->cpuWrite(addr, value);
    }
}
