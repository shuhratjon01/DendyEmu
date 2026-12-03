#include "GameSession.h"

GameSession::GameSession(const std::string& romPath, int sampleRate)
    : cart_(romPath), cpu_(bus_) {
    bus_.connect(&cart_, &ppu_, &apu_);
    ppu_.connect(&cart_);
    apu_.connect(&bus_);
    apu_.setSampleRate(sampleRate);
    reset();
}

void GameSession::reset() {
    bus_.reset();
    ppu_.reset();
    apu_.reset();
    cpu_.reset();
}

void GameSession::runFrame() {
    bus_.pad[0].poll(); // клавиатура | геймпады

    ppu_.frameComplete = false;
    while (!ppu_.frameComplete) {
        int cpuCycles = cpu_.step();
        for (int c = 0; c < cpuCycles; c++) {
            apu_.tick();                    // 1 такт APU на 1 такт CPU
            for (int k = 0; k < 3; k++) {   // 3 такта PPU на 1 такт CPU
                ppu_.tick();
                if (ppu_.nmiRequest) {
                    ppu_.nmiRequest = false;
                    cpu_.nmi();
                }
            }
        }
        cpu_.setIrqLine(apu_.irqActive());  // frame/DMC IRQ
    }
}
