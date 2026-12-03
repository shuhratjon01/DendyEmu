#include "Cartridge.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {
    bool isSupportedMapper(int id) {
        return id == 0 || id == 1 || id == 2 || id == 3 || id == 4 || id == 7 || id == 9;
    }
} // namespace

Cartridge::Cartridge(const std::string& path) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) throw std::runtime_error("Не удалось открыть файл: " + path);

    uint8_t h[16];
    f.read(reinterpret_cast<char*>(h), 16);
    if (f.gcount() != 16) throw std::runtime_error("Файл слишком короткий для iNES-заголовка");
    if (h[0] != 'N' || h[1] != 'E' || h[2] != 'S' || h[3] != 0x1A)
        throw std::runtime_error("Неверная сигнатура: это не iNES (.nes) файл");

    const size_t prgBanks = h[4];
    const size_t chrBanks = h[5];
    const uint8_t flags6 = h[6];
    const uint8_t flags7 = h[7];

    mapper_ = (flags7 & 0xF0) | (flags6 >> 4);
    if (!isSupportedMapper(mapper_)) {
        throw std::runtime_error(
            "Mapper " + std::to_string(mapper_) +
            " пока не поддерживается. Поддерживаются: 0, 1, 2, 3, 4, 7, 9");
    }
    if (prgBanks == 0) throw std::runtime_error("PRG-ROM пуст");

    if (flags6 & 0x08)      mirror_ = Mirror::FourScreen;
    else if (flags6 & 0x01) mirror_ = Mirror::Vertical;
    else                    mirror_ = Mirror::Horizontal;

    if (flags6 & 0x04) f.seekg(512, std::ios::cur); // trainer

    prgBanks16k_ = prgBanks;
    prg_.resize(prgBanks * kPrgBank16k);
    f.read(reinterpret_cast<char*>(prg_.data()), static_cast<std::streamsize>(prg_.size()));
    if (static_cast<size_t>(f.gcount()) != prg_.size())
        throw std::runtime_error("Файл обрезан: не удалось прочитать PRG-ROM");

    if (chrBanks == 0) {
        chrIsRam_ = true;
        chr_.assign(kChrBank8k, 0);
    }
    else {
        chr_.resize(chrBanks * kChrBank8k);
        f.read(reinterpret_cast<char*>(chr_.data()), static_cast<std::streamsize>(chr_.size()));
        if (static_cast<size_t>(f.gcount()) != chr_.size())
            throw std::runtime_error("Файл обрезан: не удалось прочитать CHR-ROM");
    }

    prgRam_.assign(8192, 0);
    prgBank2_ = 0;
    chrBank3_ = 0;
    prgBank7_ = 0;
    mmc3Regs_.fill(0);
}

uint8_t Cartridge::cpuRead(uint16_t addr) const {
    if (addr >= 0x8000) {
        switch (mapper_) {
        case 0:
            return prg_[(addr - 0x8000) % prg_.size()];
        case 1:
            return readPrgMapper1(addr);
        case 2: {
            const size_t bank = (addr < 0xC000) ? prgBank2_ : (prgBanks16k_ - 1);
            return prg_[(bank % prgBanks16k_) * kPrgBank16k + (addr & 0x3FFF)];
        }
        case 3:
            return prg_[(addr - 0x8000) % prg_.size()];
        case 4:
            return readPrgMapper4(addr);
        case 7: {
            const size_t num32k = std::max<size_t>(1, prg_.size() / kPrgBank32k);
            const size_t bank = prgBank7_ % num32k;
            return prg_[(bank * kPrgBank32k + (addr - 0x8000)) % prg_.size()];
        }
        case 9: {
            // MMC2: $8000-$9FFF переключаемый 8-КБ банк, $A000-$FFFF последние три 8-КБ банка
            const size_t num8k = std::max<size_t>(1, prg_.size() / kPrgBank8k);
            size_t bank8k = 0;
            if (addr < 0xA000) {
                bank8k = 0; // при необходимости можно расширить регистром $F000
            }
            else if (addr < 0xC000) {
                bank8k = num8k >= 3 ? num8k - 3 : 0;
            }
            else if (addr < 0xE000) {
                bank8k = num8k >= 2 ? num8k - 2 : 0;
            }
            else {
                bank8k = num8k - 1;
            }
            return prg_[(bank8k * kPrgBank8k + (addr & 0x1FFF)) % prg_.size()];
        }
        default:
            return 0;
        }
    }

    if (addr >= 0x6000 && addr < 0x8000) {
        if (mapper_ == 4 && (!mmc3PrgRamEnable_)) return 0;
        return prgRam_[addr - 0x6000];
    }

    return 0;
}

void Cartridge::cpuWrite(uint16_t addr, uint8_t value) {
    if (addr >= 0x6000 && addr < 0x8000) {
        if (mapper_ == 4 && (!mmc3PrgRamEnable_ || mmc3PrgRamWriteProtect_)) return;
        prgRam_[addr - 0x6000] = value;
        return;
    }

    if (addr >= 0x8000) {
        switch (mapper_) {
        case 0:
            break;
        case 1:
            writeMapper1(addr, value);
            break;
        case 2:
            prgBank2_ = static_cast<size_t>(value) % prgBanks16k_;
            break;
        case 3:
            chrBank3_ = static_cast<size_t>(value & 0x03);
            break;
        case 4:
            writeMapper4(addr, value);
            break;
        case 7:
            prgBank7_ = static_cast<size_t>(value & 0x0F);
            if (mirror_ != Mirror::FourScreen) {
                mirror_ = (value & 0x10) ? Mirror::SingleScreenUpper : Mirror::SingleScreenLower;
            }
            break;
        case 9:
            // Регистры MMC2:
            // $A000-$AFFF: выбор PRG банка (младшие 4 бита)
            // $B000-$BFFF: CHR FD/0000
            // $C000-$CFFF: CHR FE/0000
            // $D000-$DFFF: CHR FD/1000
            // $E000-$EFFF: CHR FE/1000
            // $F000-$FFFF: зеркалирование (бит 0: 0 = Vertical, 1 = Horizontal)
            if (addr >= 0xB000 && addr < 0xC000)      mmc2Chr0Fd_ = value & 0x1F;
            else if (addr >= 0xC000 && addr < 0xD000) mmc2Chr0Fe_ = value & 0x1F;
            else if (addr >= 0xD000 && addr < 0xE000) mmc2Chr1Fd_ = value & 0x1F;
            else if (addr >= 0xE000 && addr < 0xF000) mmc2Chr1Fe_ = value & 0x1F;
            else if (addr >= 0xF000 && mirror_ != Mirror::FourScreen) {
                mirror_ = (value & 0x01) ? Mirror::Horizontal : Mirror::Vertical;
            }
            break;
        default:
            break;
        }
    }
}

uint8_t Cartridge::ppuRead(uint16_t addr) const {
    const uint16_t a = addr & 0x1FFF;
    if (chr_.empty()) return 0;

    switch (mapper_) {
    case 1:
        return readChrMapper1(a);
    case 3: {
        const size_t num8k = std::max<size_t>(1, chr_.size() / kChrBank8k);
        const size_t bank = chrBank3_ % num8k;
        return chr_[(bank * kChrBank8k + a) % chr_.size()];
    }
    case 4:
        return readChrMapper4(a);
    case 9:
        return readChrMapper9(a);
    case 0:
    case 2:
    case 7:
    default:
        return chr_[a % chr_.size()];
    }
}

void Cartridge::ppuWrite(uint16_t addr, uint8_t value) {
    if (!chrIsRam_ || chr_.empty()) return;
    const uint16_t a = addr & 0x1FFF;

    switch (mapper_) {
    case 1: {
        if (mmc1Ctrl_ & 0x10) {
            // 4-КБ режим CHR-RAM
            const size_t num4k = std::max<size_t>(1, chr_.size() / kChrBank4k);
            const size_t bank = ((a < 0x1000) ? mmc1Chr0_ : mmc1Chr1_) % num4k;
            chr_[(bank * kChrBank4k + (a & 0x0FFF)) % chr_.size()] = value;
        }
        else {
            // 8-КБ режим CHR-RAM
            const size_t num8k = std::max<size_t>(1, chr_.size() / kChrBank8k);
            const size_t bank = (mmc1Chr0_ >> 1) % num8k;
            chr_[(bank * kChrBank8k + a) % chr_.size()] = value;
        }
        break;
    }
    default:
        chr_[a % chr_.size()] = value;
        break;
    }
}

void Cartridge::clockScanlineIrq() {
    if (mapper_ != 4) return;

    if (mmc3IrqCounter_ == 0 || mmc3IrqReload_) {
        mmc3IrqCounter_ = mmc3IrqLatch_;
        mmc3IrqReload_ = false;
    }
    else {
        --mmc3IrqCounter_;
    }

    if (mmc3IrqCounter_ == 0 && mmc3IrqEnabled_) {
        irqPending_ = true;
    }
}

// --- Mapper 1 (MMC1) ---
void Cartridge::writeMapper1(uint16_t addr, uint8_t value) {
    if (value & 0x80) {
        // Сброс сдвигового регистра
        mmc1Shift_ = 0x10;
        mmc1Buffer_ = 0;
        mmc1Ctrl_ |= 0x0C;
        return;
    }

    const bool lastBit = (mmc1Shift_ & 0x01) != 0;
    mmc1Buffer_ >>= 1;
    mmc1Buffer_ |= static_cast<uint8_t>((value & 0x01) << 4);
    mmc1Shift_ >>= 1;

    if (lastBit) {
        applyMmc1Register(addr, mmc1Buffer_);
        mmc1Shift_ = 0x10;
        mmc1Buffer_ = 0;
    }
}

void Cartridge::applyMmc1Register(uint16_t addr, uint8_t value) {
    if (addr <= 0x9FFF) {
        mmc1Ctrl_ = value & 0x1F;
        if (mirror_ != Mirror::FourScreen) {
            switch (mmc1Ctrl_ & 0x03) {
            case 0: mirror_ = Mirror::SingleScreenLower; break;
            case 1: mirror_ = Mirror::SingleScreenUpper; break;
            case 2: mirror_ = Mirror::Vertical; break;
            case 3: mirror_ = Mirror::Horizontal; break;
            }
        }
    }
    else if (addr <= 0xBFFF) {
        mmc1Chr0_ = value & 0x1F;
    }
    else if (addr <= 0xDFFF) {
        mmc1Chr1_ = value & 0x1F;
    }
    else {
        mmc1Prg_ = value & 0x1F;
    }
}

uint8_t Cartridge::readPrgMapper1(uint16_t addr) const {
    const size_t num16k = std::max<size_t>(1, prg_.size() / kPrgBank16k);
    const uint8_t prgMode = (mmc1Ctrl_ >> 2) & 0x03;
    const uint8_t bank4 = mmc1Prg_ & 0x0F;

    if (prgMode == 0 || prgMode == 1) {
        // 32-КБ режим (младший бит номера банка игнорируется)
        const size_t bank32 = (bank4 >> 1) % std::max<size_t>(1, num16k / 2);
        const size_t offset = static_cast<size_t>(addr - 0x8000);
        return prg_[(bank32 * kPrgBank32k + offset) % prg_.size()];
    }

    size_t bank16 = 0;
    if (prgMode == 2) {
        // $8000-$BFFF фиксирован на 0-м банке, $C000-$FFFF переключаемый
        bank16 = (addr < 0xC000) ? 0 : (bank4 % num16k);
    }
    else {
        // prgMode == 3: $8000-$BFFF переключаемый, $C000-$FFFF фиксирован на последнем банке
        bank16 = (addr < 0xC000) ? (bank4 % num16k) : (num16k - 1);
    }

    return prg_[(bank16 * kPrgBank16k + (addr & 0x3FFF)) % prg_.size()];
}

uint8_t Cartridge::readChrMapper1(uint16_t addr) const {
    if (mmc1Ctrl_ & 0x10) {
        // Два независимых 4-КБ банка
        const size_t num4k = std::max<size_t>(1, chr_.size() / kChrBank4k);
        const size_t bank = ((addr < 0x1000) ? mmc1Chr0_ : mmc1Chr1_) % num4k;
        return chr_[(bank * kChrBank4k + (addr & 0x0FFF)) % chr_.size()];
    }

    // Один 8-КБ банк
    const size_t num8k = std::max<size_t>(1, chr_.size() / kChrBank8k);
    const size_t bank = (mmc1Chr0_ >> 1) % num8k;
    return chr_[(bank * kChrBank8k + addr) % chr_.size()];
}

// --- Mapper 4 (MMC3) ---
void Cartridge::writeMapper4(uint16_t addr, uint8_t value) {
    const bool even = (addr & 0x0001) == 0;

    if (addr <= 0x9FFF) {
        if (even) {
            mmc3BankSelect_ = value;
        }
        else {
            mmc3Regs_[mmc3BankSelect_ & 0x07] = value;
        }
    }
    else if (addr <= 0xBFFF) {
        if (even) {
            if (mirror_ != Mirror::FourScreen) {
                mirror_ = (value & 0x01) ? Mirror::Horizontal : Mirror::Vertical;
            }
        }
        else {
            mmc3PrgRamWriteProtect_ = (value & 0x40) != 0;
            mmc3PrgRamEnable_ = (value & 0x80) != 0;
        }
    }
    else if (addr <= 0xDFFF) {
        if (even) {
            mmc3IrqLatch_ = value;
        }
        else {
            mmc3IrqReload_ = true;
        }
    }
    else {
        if (even) {
            mmc3IrqEnabled_ = false;
            irqPending_ = false;
        }
        else {
            mmc3IrqEnabled_ = true;
        }
    }
}

uint8_t Cartridge::readPrgMapper4(uint16_t addr) const {
    const size_t num8k = std::max<size_t>(1, prg_.size() / kPrgBank8k);
    const bool prgMode1 = (mmc3BankSelect_ & 0x40) != 0;

    const size_t r6 = mmc3Regs_[6] & 0x3F;
    const size_t r7 = mmc3Regs_[7] & 0x3F;
    const size_t secondLast = num8k >= 2 ? num8k - 2 : 0;
    const size_t last = num8k - 1;

    size_t bank8k = 0;
    if (addr < 0xA000) {
        bank8k = prgMode1 ? secondLast : (r6 % num8k);
    }
    else if (addr < 0xC000) {
        bank8k = r7 % num8k;
    }
    else if (addr < 0xE000) {
        bank8k = prgMode1 ? (r6 % num8k) : secondLast;
    }
    else {
        bank8k = last;
    }

    return prg_[(bank8k * kPrgBank8k + (addr & 0x1FFF)) % prg_.size()];
}

uint8_t Cartridge::readChrMapper4(uint16_t addr) const {
    const size_t num1k = std::max<size_t>(1, chr_.size() / kChrBank1k);
    const bool chrMode1 = (mmc3BankSelect_ & 0x80) != 0;

    const uint8_t r0 = mmc3Regs_[0] & 0xFE;
    const uint8_t r1 = mmc3Regs_[1] & 0xFE;
    const uint8_t r2 = mmc3Regs_[2];
    const uint8_t r3 = mmc3Regs_[3];
    const uint8_t r4 = mmc3Regs_[4];
    const uint8_t r5 = mmc3Regs_[5];

    // 8 слотов по 1 КБ ($0000-$1FFF)
    const size_t slot = addr >> 10; // 0..7
    size_t bank1k = 0;

    if (!chrMode1) {
        switch (slot) {
        case 0: bank1k = r0; break;
        case 1: bank1k = r0 + 1; break;
        case 2: bank1k = r1; break;
        case 3: bank1k = r1 + 1; break;
        case 4: bank1k = r2; break;
        case 5: bank1k = r3; break;
        case 6: bank1k = r4; break;
        case 7: bank1k = r5; break;
        }
    }
    else {
        switch (slot) {
        case 0: bank1k = r2; break;
        case 1: bank1k = r3; break;
        case 2: bank1k = r4; break;
        case 3: bank1k = r5; break;
        case 4: bank1k = r0; break;
        case 5: bank1k = r0 + 1; break;
        case 6: bank1k = r1; break;
        case 7: bank1k = r1 + 1; break;
        }
    }

    return chr_[((bank1k % num1k) * kChrBank1k + (addr & 0x03FF)) % chr_.size()];
}

// --- Mapper 9 (MMC2) ---
uint8_t Cartridge::readChrMapper9(uint16_t addr) const {
    const size_t num4k = std::max<size_t>(1, chr_.size() / kChrBank4k);
    const bool upper = (addr & 0x1000) != 0;

    size_t bank4k = 0;
    if (!upper) {
        bank4k = (mmc2Latch0_ == 0xFD) ? mmc2Chr0Fd_ : mmc2Chr0Fe_;
    }
    else {
        bank4k = (mmc2Latch1_ == 0xFD) ? mmc2Chr1Fd_ : mmc2Chr1Fe_;
    }

    const uint8_t out = chr_[((bank4k % num4k) * kChrBank4k + (addr & 0x0FFF)) % chr_.size()];

    // Обновление защёлок при чтении специальных адресов PPU
    if (!upper) {
        if (addr == 0x0FD8) mmc2Latch0_ = 0xFD;
        else if (addr == 0x0FE8) mmc2Latch0_ = 0xFE;
    }
    else {
        if (addr >= 0x1FD8 && addr <= 0x1FDF) mmc2Latch1_ = 0xFD;
        else if (addr >= 0x1FE8 && addr <= 0x1FEF) mmc2Latch1_ = 0xFE;
    }

    return out;
}