#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Картридж iNES.
// Поддерживаемые мапперы:
//   0 - NROM  (16/32 КБ PRG, без переключения банков)
//   1 - MMC1  (последовательная запись 5 бит, банки PRG/CHR и зеркалирование)
//   2 - UxROM (PRG банками по 16 КБ: $8000-$BFFF переключаемый, $C000-$FFFF фиксированный)
//   3 - CNROM (переключение 8-КБ банков CHR-ROM)
//   4 - MMC3  (8-КБ банки PRG, 1/2-КБ банки CHR, зеркалирование, заготовка счётчика IRQ)
//   7 - AxROM (32-КБ банки PRG и одноэкранное зеркалирование)
//   9 - MMC2  (4-КБ банки CHR с переключением по защёлкам $FD8/$FE8)
class Cartridge {
public:
    enum class Mirror {
        Horizontal,
        Vertical,
        FourScreen,
        SingleScreenLower,
        SingleScreenUpper
    };

    // Бросает std::runtime_error при ошибке чтения/формата или неподдерживаемом маппере
    explicit Cartridge(const std::string& path);

    uint8_t cpuRead(uint16_t addr) const;
    void    cpuWrite(uint16_t addr, uint8_t value);
    uint8_t ppuRead(uint16_t addr) const;
    void    ppuWrite(uint16_t addr, uint8_t value);

    // Опциональный хук для MMC3 при переходе на новую видимую строку PPU
    void clockScanlineIrq();
    bool irqPending() const { return irqPending_; }
    void clearIrq() { irqPending_ = false; }

    Mirror mirror() const { return mirror_; }
    int    mapperId() const { return mapper_; }

private:
    static constexpr size_t kPrgBank16k = 16 * 1024;
    static constexpr size_t kPrgBank8k = 8 * 1024;
    static constexpr size_t kPrgBank32k = 32 * 1024;
    static constexpr size_t kChrBank8k = 8 * 1024;
    static constexpr size_t kChrBank4k = 4 * 1024;
    static constexpr size_t kChrBank2k = 2 * 1024;
    static constexpr size_t kChrBank1k = 1 * 1024;

    std::vector<uint8_t> prg_;
    std::vector<uint8_t> chr_;
    std::vector<uint8_t> prgRam_;
    bool   chrIsRam_ = false;
    int    mapper_ = 0;
    mutable Mirror mirror_ = Mirror::Horizontal;

    // Mapper 2 (UxROM)
    size_t prgBanks16k_ = 1;
    size_t prgBank2_ = 0;

    // Mapper 1 (MMC1)
    mutable uint8_t mmc1Shift_ = 0x10; // бит 4 = флаг сброса/счётчика (5 сдвигов)
    mutable uint8_t mmc1Buffer_ = 0;
    mutable uint8_t mmc1Ctrl_ = 0x0C; // PRG mode 3 ($8000 переключаемый, $C000 фиксированный)
    mutable uint8_t mmc1Chr0_ = 0;
    mutable uint8_t mmc1Chr1_ = 0;
    mutable uint8_t mmc1Prg_ = 0;

    // Mapper 3 (CNROM)
    size_t chrBank3_ = 0;

    // Mapper 4 (MMC3)
    uint8_t mmc3BankSelect_ = 0;
    std::array<uint8_t, 8> mmc3Regs_{};
    bool mmc3PrgRamEnable_ = true;
    bool mmc3PrgRamWriteProtect_ = false;
    uint8_t mmc3IrqLatch_ = 0;
    uint8_t mmc3IrqCounter_ = 0;
    bool mmc3IrqReload_ = false;
    bool mmc3IrqEnabled_ = false;
    mutable bool irqPending_ = false;

    // Mapper 7 (AxROM)
    size_t prgBank7_ = 0;

    // Mapper 9 (MMC2)
    mutable uint8_t mmc2Latch0_ = 0xFE; // $FE или $FD
    mutable uint8_t mmc2Latch1_ = 0xFE; // $FE или $FD
    uint8_t mmc2Chr0Fd_ = 0;
    uint8_t mmc2Chr0Fe_ = 0;
    uint8_t mmc2Chr1Fd_ = 0;
    uint8_t mmc2Chr1Fe_ = 0;

    // Вспомогательные методы чтения/записи по мапперам
    uint8_t readPrgMapper1(uint16_t addr) const;
    void    writeMapper1(uint16_t addr, uint8_t value);
    void    applyMmc1Register(uint16_t addr, uint8_t value);
    uint8_t readChrMapper1(uint16_t addr) const;

    uint8_t readPrgMapper4(uint16_t addr) const;
    void    writeMapper4(uint16_t addr, uint8_t value);
    uint8_t readChrMapper4(uint16_t addr) const;

    uint8_t readChrMapper9(uint16_t addr) const;
};