#pragma once
#include <array>
#include <cstdint>

class Bus;

// Процессор 6502 (Ricoh 2A03 без BCD): все официальные инструкции
class CPU6502 {
public:
    enum Flag : uint8_t {
        C = 0x01, Z = 0x02, I = 0x04, D = 0x08,
        B = 0x10, U = 0x20, V = 0x40, N = 0x80
    };

    explicit CPU6502(Bus& bus) : bus_(bus) {}

    void reset();
    void nmi() { nmiPending_ = true; }
    void irq() { irqPending_ = true; }          // одиночный запрос IRQ
    void setIrqLine(bool level) { irqLine_ = level; } // уровневая линия IRQ (APU)

    // Выполняет одну инструкцию (или вход в прерывание), возвращает число тактов
    int step();

    uint8_t  A = 0, X = 0, Y = 0, SP = 0xFD, P = 0x24;
    uint16_t PC = 0;
    uint64_t cycles = 0;

private:
    enum class Mode : uint8_t { IMP, ACC, IMM, ZP0, ZPX, ZPY, ABS, ABX, ABY, IND, IZX, IZY, REL };
    enum class Op : uint8_t {
        ADC, AND, ASL, BCC, BCS, BEQ, BIT, BMI, BNE, BPL, BRK, BVC, BVS, CLC, CLD, CLI, CLV,
        CMP, CPX, CPY, DEC, DEX, DEY, EOR, INC, INX, INY, JMP, JSR, LDA, LDX, LDY, LSR, NOP,
        ORA, PHA, PHP, PLA, PLP, ROL, ROR, RTI, RTS, SBC, SEC, SED, SEI, STA, STX, STY,
        TAX, TAY, TSX, TXA, TXS, TYA, XXX
    };
    struct Instr { Op op; Mode mode; uint8_t cycles; bool pageCross; };

    static const std::array<Instr, 256>& table();

    uint8_t  read(uint16_t a);
    void     write(uint16_t a, uint8_t v);
    uint16_t read16(uint16_t a);
    void     push(uint8_t v);
    uint8_t  pop();
    void     push16(uint16_t v);
    uint16_t pop16();

    bool getFlag(Flag f) const { return (P & f) != 0; }
    void setFlag(Flag f, bool v) { if (v) P |= f; else P &= static_cast<uint8_t>(~f); }
    void setZN(uint8_t v) { setFlag(Z, v == 0); setFlag(N, (v & 0x80) != 0); }

    void interrupt(uint16_t vector, bool brk);
    void adc(uint8_t v);
    void compare(uint8_t reg, uint8_t v);

    Bus&  bus_;
    bool  nmiPending_ = false;
    bool  irqPending_ = false;
    bool  irqLine_ = false;
};
