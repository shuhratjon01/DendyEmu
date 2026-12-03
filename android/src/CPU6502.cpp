#include "CPU6502.h"
#include "Bus.h"

// ---------------------------------------------------------------------------
// Таблица опкодов (только официальные; неофициальные выполняются как NOP)
// ---------------------------------------------------------------------------
const std::array<CPU6502::Instr, 256>& CPU6502::table() {
    static const std::array<Instr, 256> t = [] {
        std::array<Instr, 256> t{};
        for (auto& i : t) i = Instr{Op::XXX, Mode::IMP, 2, false};
#define DEF(code, o, m, cy, p) t[code] = Instr{Op::o, Mode::m, cy, p}
        DEF(0x00, BRK, IMP, 7, false); DEF(0x01, ORA, IZX, 6, false); DEF(0x05, ORA, ZP0, 3, false);
        DEF(0x06, ASL, ZP0, 5, false); DEF(0x08, PHP, IMP, 3, false); DEF(0x09, ORA, IMM, 2, false);
        DEF(0x0A, ASL, ACC, 2, false); DEF(0x0D, ORA, ABS, 4, false); DEF(0x0E, ASL, ABS, 6, false);
        DEF(0x10, BPL, REL, 2, false); DEF(0x11, ORA, IZY, 5, true);  DEF(0x15, ORA, ZPX, 4, false);
        DEF(0x16, ASL, ZPX, 6, false); DEF(0x18, CLC, IMP, 2, false); DEF(0x19, ORA, ABY, 4, true);
        DEF(0x1D, ORA, ABX, 4, true);  DEF(0x1E, ASL, ABX, 7, false);
        DEF(0x20, JSR, ABS, 6, false); DEF(0x21, AND, IZX, 6, false); DEF(0x24, BIT, ZP0, 3, false);
        DEF(0x25, AND, ZP0, 3, false); DEF(0x26, ROL, ZP0, 5, false); DEF(0x28, PLP, IMP, 4, false);
        DEF(0x29, AND, IMM, 2, false); DEF(0x2A, ROL, ACC, 2, false); DEF(0x2C, BIT, ABS, 4, false);
        DEF(0x2D, AND, ABS, 4, false); DEF(0x2E, ROL, ABS, 6, false);
        DEF(0x30, BMI, REL, 2, false); DEF(0x31, AND, IZY, 5, true);  DEF(0x35, AND, ZPX, 4, false);
        DEF(0x36, ROL, ZPX, 6, false); DEF(0x38, SEC, IMP, 2, false); DEF(0x39, AND, ABY, 4, true);
        DEF(0x3D, AND, ABX, 4, true);  DEF(0x3E, ROL, ABX, 7, false);
        DEF(0x40, RTI, IMP, 6, false); DEF(0x41, EOR, IZX, 6, false); DEF(0x45, EOR, ZP0, 3, false);
        DEF(0x46, LSR, ZP0, 5, false); DEF(0x48, PHA, IMP, 3, false); DEF(0x49, EOR, IMM, 2, false);
        DEF(0x4A, LSR, ACC, 2, false); DEF(0x4C, JMP, ABS, 3, false); DEF(0x4D, EOR, ABS, 4, false);
        DEF(0x4E, LSR, ABS, 6, false);
        DEF(0x50, BVC, REL, 2, false); DEF(0x51, EOR, IZY, 5, true);  DEF(0x55, EOR, ZPX, 4, false);
        DEF(0x56, LSR, ZPX, 6, false); DEF(0x58, CLI, IMP, 2, false); DEF(0x59, EOR, ABY, 4, true);
        DEF(0x5D, EOR, ABX, 4, true);  DEF(0x5E, LSR, ABX, 7, false);
        DEF(0x60, RTS, IMP, 6, false); DEF(0x61, ADC, IZX, 6, false); DEF(0x65, ADC, ZP0, 3, false);
        DEF(0x66, ROR, ZP0, 5, false); DEF(0x68, PLA, IMP, 4, false); DEF(0x69, ADC, IMM, 2, false);
        DEF(0x6A, ROR, ACC, 2, false); DEF(0x6C, JMP, IND, 5, false); DEF(0x6D, ADC, ABS, 4, false);
        DEF(0x6E, ROR, ABS, 6, false);
        DEF(0x70, BVS, REL, 2, false); DEF(0x71, ADC, IZY, 5, true);  DEF(0x75, ADC, ZPX, 4, false);
        DEF(0x76, ROR, ZPX, 6, false); DEF(0x78, SEI, IMP, 2, false); DEF(0x79, ADC, ABY, 4, true);
        DEF(0x7D, ADC, ABX, 4, true);  DEF(0x7E, ROR, ABX, 7, false);
        DEF(0x81, STA, IZX, 6, false); DEF(0x84, STY, ZP0, 3, false); DEF(0x85, STA, ZP0, 3, false);
        DEF(0x86, STX, ZP0, 3, false); DEF(0x88, DEY, IMP, 2, false); DEF(0x8A, TXA, IMP, 2, false);
        DEF(0x8C, STY, ABS, 4, false); DEF(0x8D, STA, ABS, 4, false); DEF(0x8E, STX, ABS, 4, false);
        DEF(0x90, BCC, REL, 2, false); DEF(0x91, STA, IZY, 6, false); DEF(0x94, STY, ZPX, 4, false);
        DEF(0x95, STA, ZPX, 4, false); DEF(0x96, STX, ZPY, 4, false); DEF(0x98, TYA, IMP, 2, false);
        DEF(0x99, STA, ABY, 5, false); DEF(0x9A, TXS, IMP, 2, false); DEF(0x9D, STA, ABX, 5, false);
        DEF(0xA0, LDY, IMM, 2, false); DEF(0xA1, LDA, IZX, 6, false); DEF(0xA2, LDX, IMM, 2, false);
        DEF(0xA4, LDY, ZP0, 3, false); DEF(0xA5, LDA, ZP0, 3, false); DEF(0xA6, LDX, ZP0, 3, false);
        DEF(0xA8, TAY, IMP, 2, false); DEF(0xA9, LDA, IMM, 2, false); DEF(0xAA, TAX, IMP, 2, false);
        DEF(0xAC, LDY, ABS, 4, false); DEF(0xAD, LDA, ABS, 4, false); DEF(0xAE, LDX, ABS, 4, false);
        DEF(0xB0, BCS, REL, 2, false); DEF(0xB1, LDA, IZY, 5, true);  DEF(0xB4, LDY, ZPX, 4, false);
        DEF(0xB5, LDA, ZPX, 4, false); DEF(0xB6, LDX, ZPY, 4, false); DEF(0xB8, CLV, IMP, 2, false);
        DEF(0xB9, LDA, ABY, 4, true);  DEF(0xBA, TSX, IMP, 2, false); DEF(0xBC, LDY, ABX, 4, true);
        DEF(0xBD, LDA, ABX, 4, true);  DEF(0xBE, LDX, ABY, 4, true);
        DEF(0xC0, CPY, IMM, 2, false); DEF(0xC1, CMP, IZX, 6, false); DEF(0xC4, CPY, ZP0, 3, false);
        DEF(0xC5, CMP, ZP0, 3, false); DEF(0xC6, DEC, ZP0, 5, false); DEF(0xC8, INY, IMP, 2, false);
        DEF(0xC9, CMP, IMM, 2, false); DEF(0xCA, DEX, IMP, 2, false); DEF(0xCC, CPY, ABS, 4, false);
        DEF(0xCD, CMP, ABS, 4, false); DEF(0xCE, DEC, ABS, 6, false);
        DEF(0xD0, BNE, REL, 2, false); DEF(0xD1, CMP, IZY, 5, true);  DEF(0xD5, CMP, ZPX, 4, false);
        DEF(0xD6, DEC, ZPX, 6, false); DEF(0xD8, CLD, IMP, 2, false); DEF(0xD9, CMP, ABY, 4, true);
        DEF(0xDD, CMP, ABX, 4, true);  DEF(0xDE, DEC, ABX, 7, false);
        DEF(0xE0, CPX, IMM, 2, false); DEF(0xE1, SBC, IZX, 6, false); DEF(0xE4, CPX, ZP0, 3, false);
        DEF(0xE5, SBC, ZP0, 3, false); DEF(0xE6, INC, ZP0, 5, false); DEF(0xE8, INX, IMP, 2, false);
        DEF(0xE9, SBC, IMM, 2, false); DEF(0xEA, NOP, IMP, 2, false); DEF(0xEC, CPX, ABS, 4, false);
        DEF(0xED, SBC, ABS, 4, false); DEF(0xEE, INC, ABS, 6, false);
        DEF(0xF0, BEQ, REL, 2, false); DEF(0xF1, SBC, IZY, 5, true);  DEF(0xF5, SBC, ZPX, 4, false);
        DEF(0xF6, INC, ZPX, 6, false); DEF(0xF8, SED, IMP, 2, false); DEF(0xF9, SBC, ABY, 4, true);
        DEF(0xFD, SBC, ABX, 4, true);  DEF(0xFE, INC, ABX, 7, false);
#undef DEF
        return t;
    }();
    return t;
}

// ---------------------------------------------------------------------------
// Доступ к шине и стек
// ---------------------------------------------------------------------------
uint8_t CPU6502::read(uint16_t a) { return bus_.read(a); }
void CPU6502::write(uint16_t a, uint8_t v) { bus_.write(a, v); }

uint16_t CPU6502::read16(uint16_t a) {
    uint8_t lo = read(a);
    uint8_t hi = read(static_cast<uint16_t>(a + 1));
    return static_cast<uint16_t>(lo | (hi << 8));
}

void CPU6502::push(uint8_t v) { write(static_cast<uint16_t>(0x0100 | SP), v); SP--; }
uint8_t CPU6502::pop() { SP++; return read(static_cast<uint16_t>(0x0100 | SP)); }
void CPU6502::push16(uint16_t v) {
    push(static_cast<uint8_t>(v >> 8));
    push(static_cast<uint8_t>(v & 0xFF));
}
uint16_t CPU6502::pop16() {
    uint8_t lo = pop();
    uint8_t hi = pop();
    return static_cast<uint16_t>(lo | (hi << 8));
}

void CPU6502::reset() {
    A = X = Y = 0;
    SP = 0xFD;
    P = I | U;
    PC = read16(0xFFFC);
    nmiPending_ = irqPending_ = false;
    cycles = 7;
}

void CPU6502::interrupt(uint16_t vector, bool brk) {
    push16(PC);
    uint8_t p = static_cast<uint8_t>((P | U) & ~B);
    if (brk) p |= B;
    push(p);
    setFlag(I, true);
    PC = read16(vector);
}

void CPU6502::adc(uint8_t v) {
    unsigned sum = static_cast<unsigned>(A) + v + (getFlag(C) ? 1u : 0u);
    setFlag(C, sum > 0xFF);
    setFlag(V, ((~(A ^ v)) & (A ^ sum) & 0x80) != 0);
    A = static_cast<uint8_t>(sum);
    setZN(A);
}

void CPU6502::compare(uint8_t reg, uint8_t v) {
    setFlag(C, reg >= v);
    setZN(static_cast<uint8_t>(reg - v));
}

// ---------------------------------------------------------------------------
// Выполнение одной инструкции
// ---------------------------------------------------------------------------
int CPU6502::step() {
    // Прерывания
    if (nmiPending_) {
        nmiPending_ = false;
        interrupt(0xFFFA, false);
        cycles += 7;
        return 7;
    }
    if ((irqPending_ || irqLine_) && !getFlag(I)) {
        irqPending_ = false;
        interrupt(0xFFFE, false);
        cycles += 7;
        return 7;
    }

    const uint8_t opcode = read(PC++);
    const Instr& in = table()[opcode];
    int cyc = in.cycles;
    bool crossed = false;
    uint16_t addr = 0;

    // Режим адресации
    switch (in.mode) {
    case Mode::IMP: case Mode::ACC: break;
    case Mode::IMM: addr = PC++; break;
    case Mode::ZP0: addr = read(PC++); break;
    case Mode::ZPX: addr = static_cast<uint8_t>(read(PC++) + X); break;
    case Mode::ZPY: addr = static_cast<uint8_t>(read(PC++) + Y); break;
    case Mode::ABS: addr = read16(PC); PC += 2; break;
    case Mode::ABX: {
        uint16_t base = read16(PC); PC += 2;
        addr = static_cast<uint16_t>(base + X);
        crossed = (base & 0xFF00) != (addr & 0xFF00);
        break;
    }
    case Mode::ABY: {
        uint16_t base = read16(PC); PC += 2;
        addr = static_cast<uint16_t>(base + Y);
        crossed = (base & 0xFF00) != (addr & 0xFF00);
        break;
    }
    case Mode::IND: {
        uint16_t ptr = read16(PC); PC += 2;
        uint8_t lo = read(ptr);
        uint8_t hi = read(static_cast<uint16_t>((ptr & 0xFF00) | ((ptr + 1) & 0x00FF))); // баг 6502
        addr = static_cast<uint16_t>(lo | (hi << 8));
        break;
    }
    case Mode::IZX: {
        uint8_t ptr = static_cast<uint8_t>(read(PC++) + X);
        uint8_t lo = read(ptr);
        uint8_t hi = read(static_cast<uint8_t>(ptr + 1));
        addr = static_cast<uint16_t>(lo | (hi << 8));
        break;
    }
    case Mode::IZY: {
        uint8_t ptr = read(PC++);
        uint8_t lo = read(ptr);
        uint8_t hi = read(static_cast<uint8_t>(ptr + 1));
        uint16_t base = static_cast<uint16_t>(lo | (hi << 8));
        addr = static_cast<uint16_t>(base + Y);
        crossed = (base & 0xFF00) != (addr & 0xFF00);
        break;
    }
    case Mode::REL: {
        int8_t off = static_cast<int8_t>(read(PC++));
        addr = static_cast<uint16_t>(PC + off);
        break;
    }
    }
    if (crossed && in.pageCross) cyc++;

    const bool acc = (in.mode == Mode::ACC);
    auto branch = [&](bool cond) {
        if (cond) {
            cyc++;
            if ((PC & 0xFF00) != (addr & 0xFF00)) cyc++;
            PC = addr;
        }
    };
    // Чтение-изменение-запись для сдвигов/INC/DEC
    auto rmw = [&](uint8_t v) {
        if (acc) A = v; else write(addr, v);
    };

    switch (in.op) {
    // --- загрузка/сохранение ---
    case Op::LDA: A = read(addr); setZN(A); break;
    case Op::LDX: X = read(addr); setZN(X); break;
    case Op::LDY: Y = read(addr); setZN(Y); break;
    case Op::STA: write(addr, A); break;
    case Op::STX: write(addr, X); break;
    case Op::STY: write(addr, Y); break;
    // --- пересылки ---
    case Op::TAX: X = A; setZN(X); break;
    case Op::TAY: Y = A; setZN(Y); break;
    case Op::TXA: A = X; setZN(A); break;
    case Op::TYA: A = Y; setZN(A); break;
    case Op::TSX: X = SP; setZN(X); break;
    case Op::TXS: SP = X; break;
    // --- стек ---
    case Op::PHA: push(A); break;
    case Op::PHP: push(static_cast<uint8_t>(P | B | U)); break;
    case Op::PLA: A = pop(); setZN(A); break;
    case Op::PLP: P = static_cast<uint8_t>((pop() & ~B) | U); break;
    // --- логика ---
    case Op::AND: A &= read(addr); setZN(A); break;
    case Op::ORA: A |= read(addr); setZN(A); break;
    case Op::EOR: A ^= read(addr); setZN(A); break;
    case Op::BIT: {
        uint8_t v = read(addr);
        setFlag(Z, (A & v) == 0);
        setFlag(V, (v & 0x40) != 0);
        setFlag(N, (v & 0x80) != 0);
        break;
    }
    // --- арифметика ---
    case Op::ADC: adc(read(addr)); break;
    case Op::SBC: adc(static_cast<uint8_t>(read(addr) ^ 0xFF)); break;
    case Op::CMP: compare(A, read(addr)); break;
    case Op::CPX: compare(X, read(addr)); break;
    case Op::CPY: compare(Y, read(addr)); break;
    case Op::INC: { uint8_t v = static_cast<uint8_t>(read(addr) + 1); write(addr, v); setZN(v); break; }
    case Op::DEC: { uint8_t v = static_cast<uint8_t>(read(addr) - 1); write(addr, v); setZN(v); break; }
    case Op::INX: X++; setZN(X); break;
    case Op::INY: Y++; setZN(Y); break;
    case Op::DEX: X--; setZN(X); break;
    case Op::DEY: Y--; setZN(Y); break;
    // --- сдвиги ---
    case Op::ASL: {
        uint8_t v = acc ? A : read(addr);
        setFlag(C, (v & 0x80) != 0);
        v = static_cast<uint8_t>(v << 1);
        setZN(v); rmw(v);
        break;
    }
    case Op::LSR: {
        uint8_t v = acc ? A : read(addr);
        setFlag(C, (v & 0x01) != 0);
        v = static_cast<uint8_t>(v >> 1);
        setZN(v); rmw(v);
        break;
    }
    case Op::ROL: {
        uint8_t v = acc ? A : read(addr);
        uint8_t carry = getFlag(C) ? 1 : 0;
        setFlag(C, (v & 0x80) != 0);
        v = static_cast<uint8_t>((v << 1) | carry);
        setZN(v); rmw(v);
        break;
    }
    case Op::ROR: {
        uint8_t v = acc ? A : read(addr);
        uint8_t carry = getFlag(C) ? 0x80 : 0;
        setFlag(C, (v & 0x01) != 0);
        v = static_cast<uint8_t>((v >> 1) | carry);
        setZN(v); rmw(v);
        break;
    }
    // --- переходы ---
    case Op::JMP: PC = addr; break;
    case Op::JSR: push16(static_cast<uint16_t>(PC - 1)); PC = addr; break;
    case Op::RTS: PC = static_cast<uint16_t>(pop16() + 1); break;
    case Op::RTI: P = static_cast<uint8_t>((pop() & ~B) | U); PC = pop16(); break;
    case Op::BRK: PC++; interrupt(0xFFFE, true); break;
    case Op::BCC: branch(!getFlag(C)); break;
    case Op::BCS: branch(getFlag(C)); break;
    case Op::BEQ: branch(getFlag(Z)); break;
    case Op::BNE: branch(!getFlag(Z)); break;
    case Op::BMI: branch(getFlag(N)); break;
    case Op::BPL: branch(!getFlag(N)); break;
    case Op::BVS: branch(getFlag(V)); break;
    case Op::BVC: branch(!getFlag(V)); break;
    // --- флаги ---
    case Op::CLC: setFlag(C, false); break;
    case Op::SEC: setFlag(C, true); break;
    case Op::CLD: setFlag(D, false); break;
    case Op::SED: setFlag(D, true); break;
    case Op::CLI: setFlag(I, false); break;
    case Op::SEI: setFlag(I, true); break;
    case Op::CLV: setFlag(V, false); break;
    case Op::NOP: case Op::XXX: break;
    }

    cyc += bus_.takeStall(); // задержка из-за OAM DMA
    cycles += static_cast<uint64_t>(cyc);
    return cyc;
}
