#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "APU2A03.h"
#include "Bus.h"
#include "Cartridge.h"
#include "CPU6502.h"
#include "PPU2C02.h"

// Одна игровая сессия: картридж + вся «железная» часть консоли.
// Создаётся при запуске игры и уничтожается при возврате в библиотеку,
// все ресурсы освобождаются деструктором (RAII).
class GameSession {
public:
    // romPath - путь в UTF-8. Бросает std::runtime_error, если ROM не загрузился.
    GameSession(const std::string& romPath, int sampleRate);

    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    void reset();     // сброс Bus/CPU/PPU/APU
    void runFrame();  // опрос ввода + один кадр эмуляции

    const uint32_t* frameBuffer() const { return ppu_.frameBuffer(); }
    const std::vector<float>& audioSamples() const { return apu_.samples(); }
    void clearAudio() { apu_.clearSamples(); }

private:
    // Порядок важен: cart_ -> bus_ -> ppu_/apu_ -> cpu_
    Cartridge cart_;
    Bus       bus_;
    PPU2C02   ppu_;
    APU2A03   apu_;
    CPU6502   cpu_;
};
