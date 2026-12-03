#include "APU2A03.h"
#include "Bus.h"

#include <cmath>

namespace {

const uint8_t kLengthTable[32] = {
    10, 254, 20,  2, 40,  4, 80,  6, 160,  8, 60, 10, 14, 12, 26, 14,
    12,  16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30
};

const uint8_t kDutyTable[4][8] = {
    {0, 1, 0, 0, 0, 0, 0, 0},   // 12.5%
    {0, 1, 1, 0, 0, 0, 0, 0},   // 25%
    {0, 1, 1, 1, 1, 0, 0, 0},   // 50%
    {1, 0, 0, 1, 1, 1, 1, 1}    // 75% (25% инвертированный)
};

const uint16_t kNoisePeriods[16] = {
    4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068
};

const uint16_t kDmcRates[16] = {
    428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54
};

// Нелинейный микшер (таблицы из документации nesdev)
struct MixTables {
    float pulse[31];
    float tnd[203];
    MixTables() {
        pulse[0] = 0.0f;
        for (int n = 1; n < 31; n++) pulse[n] = static_cast<float>(95.52 / (8128.0 / n + 100.0));
        tnd[0] = 0.0f;
        for (int n = 1; n < 203; n++) tnd[n] = static_cast<float>(163.67 / (24329.0 / n + 100.0));
    }
};
const MixTables kMix;

constexpr float kMasterGain = 0.9f;

} // namespace

// ---------------------------------------------------------------------------
// Envelope
// ---------------------------------------------------------------------------
void APU2A03::Envelope::clock() {
    if (start) {
        start = false;
        decay = 15;
        divider = volume;
    } else if (divider == 0) {
        divider = volume;
        if (decay > 0) decay--;
        else if (loop) decay = 15;
    } else {
        divider--;
    }
}

// ---------------------------------------------------------------------------
// Pulse
// ---------------------------------------------------------------------------
void APU2A03::Pulse::writeControl(uint8_t v) {
    duty = v >> 6;
    env.loop = (v & 0x20) != 0;       // также halt для length counter
    env.constant = (v & 0x10) != 0;
    env.volume = v & 0x0F;
}

void APU2A03::Pulse::writeSweep(uint8_t v) {
    sweepEnabled = (v & 0x80) != 0;
    sweepPeriod = (v >> 4) & 7;
    sweepNegate = (v & 0x08) != 0;
    sweepShift = v & 7;
    sweepReload = true;
}

void APU2A03::Pulse::writeTimerLow(uint8_t v) {
    timerPeriod = static_cast<uint16_t>((timerPeriod & 0x0700) | v);
}

void APU2A03::Pulse::writeTimerHigh(uint8_t v) {
    timerPeriod = static_cast<uint16_t>((timerPeriod & 0x00FF) | ((v & 7) << 8));
    if (enabled) length = kLengthTable[v >> 3];
    seqPos = 0;
    env.start = true;
}

void APU2A03::Pulse::clockTimer() {
    if (timer == 0) {
        timer = timerPeriod;
        seqPos = static_cast<uint8_t>((seqPos + 1) & 7);
    } else {
        timer--;
    }
}

void APU2A03::Pulse::clockLength() {
    if (!env.loop && length > 0) length--;
}

int APU2A03::Pulse::target() const {
    int change = timerPeriod >> sweepShift;
    if (sweepNegate) {
        change = -change;
        if (isPulse1) change -= 1; // Pulse 1: дополнение до единицы
    }
    return static_cast<int>(timerPeriod) + change;
}

void APU2A03::Pulse::clockSweep() {
    bool mute = timerPeriod < 8 || target() > 0x7FF;
    if (sweepDivider == 0 && sweepEnabled && sweepShift != 0 && !mute) {
        int t = target();
        timerPeriod = static_cast<uint16_t>(t < 0 ? 0 : t);
    }
    if (sweepDivider == 0 || sweepReload) {
        sweepDivider = sweepPeriod;
        sweepReload = false;
    } else {
        sweepDivider--;
    }
}

uint8_t APU2A03::Pulse::output() const {
    if (!enabled || length == 0 || timerPeriod < 8 || target() > 0x7FF) return 0;
    if (!kDutyTable[duty][seqPos]) return 0;
    return env.output();
}

// ---------------------------------------------------------------------------
// Triangle
// ---------------------------------------------------------------------------
void APU2A03::Triangle::clockTimer() {
    if (timer == 0) {
        timer = timerPeriod;
        // period < 2 даёт ультразвук - не шагаем, чтобы не было алиасинга
        if (length > 0 && linear > 0 && timerPeriod >= 2)
            seqPos = static_cast<uint8_t>((seqPos + 1) & 31);
    } else {
        timer--;
    }
}

void APU2A03::Triangle::clockLength() {
    if (!control && length > 0) length--;
}

void APU2A03::Triangle::clockLinear() {
    if (linearReloadFlag) linear = linearReload;
    else if (linear > 0) linear--;
    if (!control) linearReloadFlag = false;
}

// ---------------------------------------------------------------------------
// Noise
// ---------------------------------------------------------------------------
void APU2A03::Noise::clockTimer() {
    if (timer == 0) {
        timer = static_cast<uint16_t>(period - 1);
        uint16_t fb = static_cast<uint16_t>((shiftReg & 1) ^ ((shiftReg >> (mode ? 6 : 1)) & 1));
        shiftReg = static_cast<uint16_t>((shiftReg >> 1) | (fb << 14));
    } else {
        timer--;
    }
}

void APU2A03::Noise::clockLength() {
    if (!env.loop && length > 0) length--;
}

uint8_t APU2A03::Noise::output() const {
    if (!enabled || length == 0 || (shiftReg & 1)) return 0;
    return env.output();
}

// ---------------------------------------------------------------------------
// Общее
// ---------------------------------------------------------------------------
void APU2A03::setSampleRate(int rate) {
    if (rate < 8000) rate = 8000;
    sampleRate_ = rate;
    // ФВЧ ~37 Гц, как в железе (убирает постоянную составляющую)
    hpfR_ = std::exp(-2.0 * 3.14159265358979323846 * 37.0 / rate);
}

void APU2A03::reset() {
    pulse1_ = Pulse();
    pulse2_ = Pulse();
    pulse1_.isPulse1 = true;
    tri_ = Triangle();
    noise_ = Noise();
    dmc_ = Dmc();
    frameMode5_ = false;
    irqInhibit_ = false;
    frameIrq_ = false;
    dmcIrq_ = false;
    frameCycle_ = 0;
    oddCycle_ = false;
    sampleAcc_ = 0;
    boxSum_ = 0.0;
    boxCount_ = 0;
    hpfPrevIn_ = hpfPrevOut_ = 0.0;
    samples_.clear();
    setSampleRate(sampleRate_);
}

void APU2A03::clockQuarter() {
    pulse1_.env.clock();
    pulse2_.env.clock();
    noise_.env.clock();
    tri_.clockLinear();
}

void APU2A03::clockHalf() {
    pulse1_.clockLength();
    pulse2_.clockLength();
    tri_.clockLength();
    noise_.clockLength();
    pulse1_.clockSweep();
    pulse2_.clockSweep();
}

void APU2A03::clockFrameCounter() {
    frameCycle_++;
    if (!frameMode5_) {
        switch (frameCycle_) {
        case 7457:  clockQuarter(); break;
        case 14913: clockQuarter(); clockHalf(); break;
        case 22371: clockQuarter(); break;
        case 29828: if (!irqInhibit_) frameIrq_ = true; break;
        case 29829: clockQuarter(); clockHalf(); if (!irqInhibit_) frameIrq_ = true; break;
        case 29830: if (!irqInhibit_) frameIrq_ = true; frameCycle_ = 0; break;
        default: break;
        }
    } else {
        switch (frameCycle_) {
        case 7457:  clockQuarter(); break;
        case 14913: clockQuarter(); clockHalf(); break;
        case 22371: clockQuarter(); break;
        case 37281: clockQuarter(); clockHalf(); break;
        case 37282: frameCycle_ = 0; break;
        default: break;
        }
    }
}

// ---------------------------------------------------------------------------
// DMC
// ---------------------------------------------------------------------------
void APU2A03::dmcFetch() {
    if (!dmc_.bufferEmpty || dmc_.bytesRemaining == 0) return;
    dmc_.buffer = bus_ ? bus_->read(dmc_.curAddr) : 0;
    if (bus_) bus_->addStall(4); // DMA крадёт такты у CPU
    dmc_.curAddr = (dmc_.curAddr == 0xFFFF) ? 0x8000 : static_cast<uint16_t>(dmc_.curAddr + 1);
    dmc_.bufferEmpty = false;
    if (--dmc_.bytesRemaining == 0) {
        if (dmc_.loop) {
            dmc_.curAddr = dmc_.sampleAddr;
            dmc_.bytesRemaining = dmc_.sampleLen;
        } else if (dmc_.irqEnable) {
            dmcIrq_ = true;
        }
    }
}

void APU2A03::clockDmc() {
    if (dmc_.timer == 0) {
        dmc_.timer = static_cast<uint16_t>(dmc_.period - 1);
        if (!dmc_.silence) {
            if (dmc_.shift & 1) { if (dmc_.output <= 125) dmc_.output += 2; }
            else                { if (dmc_.output >= 2)   dmc_.output -= 2; }
            dmc_.shift >>= 1;
        }
        if (--dmc_.bitsRemaining == 0) {
            dmc_.bitsRemaining = 8;
            if (dmc_.bufferEmpty) {
                dmc_.silence = true;
            } else {
                dmc_.silence = false;
                dmc_.shift = dmc_.buffer;
                dmc_.bufferEmpty = true;
                dmcFetch();
            }
        }
    } else {
        dmc_.timer--;
    }
}

// ---------------------------------------------------------------------------
// Регистры
// ---------------------------------------------------------------------------
uint8_t APU2A03::cpuRead(uint16_t addr) {
    if (addr != 0x4015) return 0;
    uint8_t r = 0;
    if (pulse1_.length > 0)      r |= 0x01;
    if (pulse2_.length > 0)      r |= 0x02;
    if (tri_.length > 0)         r |= 0x04;
    if (noise_.length > 0)       r |= 0x08;
    if (dmc_.bytesRemaining > 0) r |= 0x10;
    if (frameIrq_)               r |= 0x40;
    if (dmcIrq_)                 r |= 0x80;
    frameIrq_ = false; // чтение сбрасывает frame IRQ
    return r;
}

void APU2A03::cpuWrite(uint16_t addr, uint8_t v) {
    switch (addr) {
    // Pulse 1
    case 0x4000: pulse1_.writeControl(v); break;
    case 0x4001: pulse1_.writeSweep(v); break;
    case 0x4002: pulse1_.writeTimerLow(v); break;
    case 0x4003: pulse1_.writeTimerHigh(v); break;
    // Pulse 2
    case 0x4004: pulse2_.writeControl(v); break;
    case 0x4005: pulse2_.writeSweep(v); break;
    case 0x4006: pulse2_.writeTimerLow(v); break;
    case 0x4007: pulse2_.writeTimerHigh(v); break;
    // Triangle
    case 0x4008:
        tri_.control = (v & 0x80) != 0;
        tri_.linearReload = v & 0x7F;
        break;
    case 0x400A:
        tri_.timerPeriod = static_cast<uint16_t>((tri_.timerPeriod & 0x0700) | v);
        break;
    case 0x400B:
        tri_.timerPeriod = static_cast<uint16_t>((tri_.timerPeriod & 0x00FF) | ((v & 7) << 8));
        if (tri_.enabled) tri_.length = kLengthTable[v >> 3];
        tri_.linearReloadFlag = true;
        break;
    // Noise
    case 0x400C:
        noise_.env.loop = (v & 0x20) != 0;
        noise_.env.constant = (v & 0x10) != 0;
        noise_.env.volume = v & 0x0F;
        break;
    case 0x400E:
        noise_.mode = (v & 0x80) != 0;
        noise_.period = kNoisePeriods[v & 0x0F];
        break;
    case 0x400F:
        if (noise_.enabled) noise_.length = kLengthTable[v >> 3];
        noise_.env.start = true;
        break;
    // DMC
    case 0x4010:
        dmc_.irqEnable = (v & 0x80) != 0;
        dmc_.loop = (v & 0x40) != 0;
        dmc_.period = kDmcRates[v & 0x0F];
        if (!dmc_.irqEnable) dmcIrq_ = false;
        break;
    case 0x4011: dmc_.output = v & 0x7F; break;
    case 0x4012: dmc_.sampleAddr = static_cast<uint16_t>(0xC000 | (v << 6)); break;
    case 0x4013: dmc_.sampleLen = static_cast<uint16_t>((v << 4) | 1); break;
    // Статус / включение каналов
    case 0x4015:
        pulse1_.enabled = (v & 0x01) != 0; if (!pulse1_.enabled) pulse1_.length = 0;
        pulse2_.enabled = (v & 0x02) != 0; if (!pulse2_.enabled) pulse2_.length = 0;
        tri_.enabled    = (v & 0x04) != 0; if (!tri_.enabled)    tri_.length = 0;
        noise_.enabled  = (v & 0x08) != 0; if (!noise_.enabled)  noise_.length = 0;
        dmcIrq_ = false;
        if (v & 0x10) {
            if (dmc_.bytesRemaining == 0) {
                dmc_.curAddr = dmc_.sampleAddr;
                dmc_.bytesRemaining = dmc_.sampleLen;
            }
            dmcFetch();
        } else {
            dmc_.bytesRemaining = 0;
        }
        break;
    // Frame counter
    case 0x4017:
        frameMode5_ = (v & 0x80) != 0;
        irqInhibit_ = (v & 0x40) != 0;
        if (irqInhibit_) frameIrq_ = false;
        frameCycle_ = 0;
        if (frameMode5_) { clockQuarter(); clockHalf(); }
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// Микширование и выдача сэмплов
// ---------------------------------------------------------------------------
float APU2A03::mix() const {
    int p = pulse1_.output() + pulse2_.output();
    int t = 3 * tri_.output() + 2 * noise_.output() + dmc_.output;
    return kMix.pulse[p] + kMix.tnd[t];
}

void APU2A03::emitSample(float v) {
    // ФВЧ: убирает DC-смещение
    double x = v;
    double y = hpfR_ * (hpfPrevOut_ + x - hpfPrevIn_);
    hpfPrevIn_ = x;
    hpfPrevOut_ = y;
    float out = static_cast<float>(y) * kMasterGain;
    if (out > 1.0f) out = 1.0f;
    if (out < -1.0f) out = -1.0f;
    if (samples_.size() < 32768) samples_.push_back(out); // защита от неограниченного роста
}

void APU2A03::tick() {
    clockFrameCounter();

    tri_.clockTimer();      // треугольник - каждый такт CPU
    noise_.clockTimer();
    clockDmc();
    if (oddCycle_) {        // pulse - каждый второй такт CPU
        pulse1_.clockTimer();
        pulse2_.clockTimer();
    }
    oddCycle_ = !oddCycle_;

    // Усреднение по окну (box filter) и ресемплинг CPU-такты -> sampleRate_
    boxSum_ += mix();
    boxCount_++;
    sampleAcc_ += sampleRate_;
    if (sampleAcc_ >= kCpuClock) {
        sampleAcc_ -= kCpuClock;
        emitSample(static_cast<float>(boxSum_ / boxCount_));
        boxSum_ = 0.0;
        boxCount_ = 0;
    }
}
