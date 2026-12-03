#pragma once
#include <cstdint>
#include <vector>

class Bus;

// Звуковой блок Ricoh 2A03: Pulse 1/2, Triangle, Noise, DMC + Frame counter.
// tick() вызывается на каждый такт CPU; готовые моно-сэмплы (float, -1..1)
// накапливаются в samples() и забираются main-циклом.
class APU2A03 {
public:
    static constexpr int kCpuClock = 1789773; // Гц (NTSC)

    void connect(Bus* bus) { bus_ = bus; }
    void setSampleRate(int rate);
    void reset();

    void tick(); // один такт CPU

    uint8_t cpuRead(uint16_t addr);               // $4015
    void    cpuWrite(uint16_t addr, uint8_t v);   // $4000-$4013, $4015, $4017

    // Линия IRQ (frame interrupt | DMC interrupt), уровневая
    bool irqActive() const { return frameIrq_ || dmcIrq_; }

    const std::vector<float>& samples() const { return samples_; }
    void clearSamples() { samples_.clear(); }

private:
    struct Envelope {
        bool    start = false, loop = false, constant = false;
        uint8_t volume = 0, divider = 0, decay = 0;
        void    clock();
        uint8_t output() const { return constant ? volume : decay; }
    };

    struct Pulse {
        Envelope env;
        bool     isPulse1 = false;
        bool     enabled = false;
        uint8_t  duty = 0, seqPos = 0;
        uint16_t timerPeriod = 0, timer = 0;
        uint8_t  length = 0;
        bool     sweepEnabled = false, sweepNegate = false, sweepReload = false;
        uint8_t  sweepPeriod = 0, sweepShift = 0, sweepDivider = 0;

        void    writeControl(uint8_t v);
        void    writeSweep(uint8_t v);
        void    writeTimerLow(uint8_t v);
        void    writeTimerHigh(uint8_t v);
        void    clockTimer();
        void    clockLength();
        void    clockSweep();
        int     target() const;
        uint8_t output() const;
    };

    struct Triangle {
        bool     enabled = false;
        bool     control = false;       // halt length / linear control
        bool     linearReloadFlag = false;
        uint8_t  linearReload = 0, linear = 0;
        uint16_t timerPeriod = 0, timer = 0;
        uint8_t  seqPos = 0;
        uint8_t  length = 0;

        void    clockTimer();
        void    clockLength();
        void    clockLinear();
        uint8_t output() const { return seqPos < 16 ? static_cast<uint8_t>(15 - seqPos)
                                                    : static_cast<uint8_t>(seqPos - 16); }
    };

    struct Noise {
        Envelope env;
        bool     enabled = false;
        bool     mode = false;          // true = metallic (короткий период, бит 6)
        uint16_t period = 4, timer = 0;
        uint16_t shiftReg = 1;
        uint8_t  length = 0;

        void    clockTimer();
        void    clockLength();
        uint8_t output() const;
    };

    struct Dmc {
        bool     irqEnable = false, loop = false;
        uint16_t period = 428, timer = 0;
        uint8_t  output = 0;
        uint16_t sampleAddr = 0xC000, curAddr = 0xC000;
        uint16_t sampleLen = 1, bytesRemaining = 0;
        uint8_t  buffer = 0, shift = 0, bitsRemaining = 8;
        bool     bufferEmpty = true, silence = true;
    };

    void clockQuarter();   // envelope + triangle linear counter
    void clockHalf();      // length counters + sweep
    void clockFrameCounter();
    void clockDmc();
    void dmcFetch();
    float mix() const;
    void emitSample(float v);

    Bus*     bus_ = nullptr;
    Pulse    pulse1_, pulse2_;
    Triangle tri_;
    Noise    noise_;
    Dmc      dmc_;

    // Frame counter
    bool     frameMode5_ = false;
    bool     irqInhibit_ = false;
    bool     frameIrq_ = false;
    bool     dmcIrq_ = false;
    uint32_t frameCycle_ = 0;
    bool     oddCycle_ = false;

    // Ресемплинг CPU-такты -> sampleRate_
    int      sampleRate_ = 44100;
    int64_t  sampleAcc_ = 0;
    double   boxSum_ = 0.0;
    int      boxCount_ = 0;
    double   hpfR_ = 0.995;
    double   hpfPrevIn_ = 0.0, hpfPrevOut_ = 0.0;
    std::vector<float> samples_;
};
