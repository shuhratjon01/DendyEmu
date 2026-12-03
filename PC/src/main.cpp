#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "APU2A03.h"
#include "Controller.h"
#include "GameSession.h"
#include "Library.h"
#include "LibraryUI.h"
#include "PPU2C02.h"
#include "Platform.h"

// ---------------------------------------------------------------------------
// Вывод звука через SDL_QueueAudio (моно, float32, 44100 Гц)
// ---------------------------------------------------------------------------
class AudioOutput {
public:
    static constexpr int kSampleRate = 44100;
    // Максимум сэмплов в очереди (~90 мс). Если больше - новые сэмплы отбрасываются,
    // чтобы звук не отставал от картинки.
    static constexpr Uint32 kMaxQueuedSamples = 4000;

    bool open() {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            std::fprintf(stderr, "Аудио отключено (SDL_InitSubSystem): %s\n", SDL_GetError());
            return false;
        }
        SDL_AudioSpec want;
        SDL_zero(want);
        want.freq = kSampleRate;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 1024;
        want.callback = nullptr; // режим очереди

        SDL_AudioSpec have;
        SDL_zero(have);
        dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (dev_ == 0) {
            std::fprintf(stderr, "Аудио отключено (SDL_OpenAudioDevice): %s\n", SDL_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }
        SDL_PauseAudioDevice(dev_, 0);
        return true;
    }

    void queue(const std::vector<float>& samples) {
        if (!dev_ || samples.empty()) return;
        Uint32 queued = SDL_GetQueuedAudioSize(dev_) / static_cast<Uint32>(sizeof(float));
        if (queued > kMaxQueuedSamples) return; // защита от накопления задержки
        SDL_QueueAudio(dev_, samples.data(), static_cast<Uint32>(samples.size() * sizeof(float)));
    }

    void clear() { if (dev_) SDL_ClearQueuedAudio(dev_); }

    void close() {
        if (dev_) {
            SDL_CloseAudioDevice(dev_);
            dev_ = 0;
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    }

private:
    SDL_AudioDeviceID dev_ = 0;
};

// ---------------------------------------------------------------------------

static bool endsWithNes(const std::string& path) {
    if (path.size() < 4) return false;
    std::string ext = path.substr(path.size() - 4);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".nes";
}

enum class Mode { Library, Playing };

int main(int argc, char** argv) {
    SDL_SetMainReady();
    const std::vector<std::string> args = platform::commandLineArgs(argc, argv);

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // чёткие пиксели игры
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow("Dendy/NES emulator",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1024, 768, SDL_WINDOW_RESIZABLE);
    if (!window) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 640, 480);

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_Texture* gameTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING, PPU2C02::WIDTH, PPU2C02::HEIGHT);
    if (!gameTexture) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    // --- Dear ImGui ---
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // не создавать imgui.ini
    LibraryUI::setupFonts(io); // шрифты с кириллицей
    LibraryUI::applyTheme();   // тёмная тема лаунчера
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    Controller::initInput();
    AudioOutput audio;
    audio.open();

    {
        Library library(renderer);
        LibraryUI ui;
        if (!library.load()) ui.setStatus(library.lastError(), true);

        std::unique_ptr<GameSession> session;
        std::string currentTitle;
        Mode mode = Mode::Library;

        const Uint64 freq = SDL_GetPerformanceFrequency();
        const Uint64 frameTicks = static_cast<Uint64>(static_cast<double>(freq) / 60.0988);
        Uint64 nextFrame = SDL_GetPerformanceCounter();
        Uint64 fpsStart = nextFrame;
        int fpsFrames = 0;
        int fps = 60;
        Uint32 lastMouseMove = 0;

        // --- запуск/остановка игры ---
        auto stopGame = [&]() {
            session.reset();      // деструктор освобождает картридж, шину, CPU/PPU/APU
            audio.clear();
            mode = Mode::Library;
            SDL_SetWindowTitle(window, "Dendy/NES emulator");
        };
        auto startGame = [&](size_t index) {
            if (index >= library.size()) return;
            GameEntry& g = library.at(index);
            try {
                std::unique_ptr<GameSession> s = std::make_unique<GameSession>(g.romPath, AudioOutput::kSampleRate);
                g.romMissing = false;
                session = std::move(s);
            } catch (const std::exception& e) {
                g.romMissing = !library.fileExists(g.romPath);
                ui.setStatus(std::string("Не удалось запустить игру: ") + e.what(), true);
                return;
            }
            currentTitle = g.title;
            audio.clear();
            mode = Mode::Playing;
            SDL_SetWindowTitle(window, ("Dendy/NES emulator - " + currentTitle).c_str());
            nextFrame = SDL_GetPerformanceCounter();
            fpsStart = nextFrame;
            fpsFrames = 0;
            lastMouseMove = SDL_GetTicks();
        };
        auto addFromPath = [&](const std::string& path) -> int {
            bool added = false;
            int idx = library.addRom(path, added);
            if (idx >= 0 && added) {
                if (!library.save()) ui.setStatus(library.lastError(), true);
                else ui.setStatus("Добавлено: " + library.at(static_cast<size_t>(idx)).title, false);
            }
            return idx;
        };

        // Игра из командной строки: добавляем в библиотеку и сразу запускаем
        if (args.size() >= 2) {
            int idx = addFromPath(args[1]);
            if (idx >= 0) startGame(static_cast<size_t>(idx));
        }

        bool running = true;
        while (running) {
            int pendingLaunch = -1;
            bool pendingStop = false;

            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                ImGui_ImplSDL2_ProcessEvent(&e);
                if (Controller::handleEvent(e)) continue; // hotplug геймпадов

                switch (e.type) {
                case SDL_QUIT:
                    running = false;
                    break;
                case SDL_DROPFILE:
                    if (e.drop.file) {
                        std::string dropped = e.drop.file;
                        SDL_free(e.drop.file);
                        if (endsWithNes(dropped)) addFromPath(dropped);
                        else ui.setStatus("Перетащите файл с расширением .nes", true);
                    }
                    break;
                case SDL_MOUSEMOTION:
                case SDL_MOUSEBUTTONDOWN:
                    lastMouseMove = SDL_GetTicks();
                    break;
                case SDL_KEYDOWN:
                    if (!e.key.repeat) {
                        if (e.key.keysym.sym == SDLK_F11) {
                            const Uint32 windowFlags = SDL_GetWindowFlags(window);
                            const bool isFullscreen = (windowFlags & SDL_WINDOW_FULLSCREEN) != 0;
                            SDL_SetWindowFullscreen(window,
                                isFullscreen ? 0u : SDL_WINDOW_FULLSCREEN_DESKTOP);
                        }
                        else if (mode == Mode::Playing) {
                            if (e.key.keysym.sym == SDLK_ESCAPE) pendingStop = true;
                            else if (e.key.keysym.sym == SDLK_r) {
                                session->reset();
                                audio.clear();
                            }
                        }
                    }
                    break;
                default:
                    break;
                }
            }

            Controller::updateActions();
            if (mode == Mode::Playing && session) {
                if (Controller::actionPressed(Controller::Action::BackToLibrary)) pendingStop = true;
                if (Controller::actionPressed(Controller::Action::ResetGame)) {
                    session->reset();
                    audio.clear();
                }
            }

            // ---------- кадр интерфейса ----------
            ImGui_ImplSDLRenderer2_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            int outW = 0, outH = 0;
            SDL_GetRendererOutputSize(renderer, &outW, &outH);

            if (mode == Mode::Library) {
                int launch = ui.draw(library, window);
                if (launch >= 0) pendingLaunch = launch;
            } else if (session) {
                session->runFrame();
                audio.queue(session->audioSamples());
                session->clearAudio();
                SDL_UpdateTexture(gameTexture, nullptr, session->frameBuffer(),
                                  PPU2C02::WIDTH * static_cast<int>(sizeof(uint32_t)));

                const bool overlayVisible = (SDL_GetTicks() - lastMouseMove) < 2500;
                // Вызываем каждый кадр, чтобы оверлей мог плавно исчезать после тайм-аута.
                const OverlayAction overlayAction = drawGameOverlay(currentTitle, fps, overlayVisible);
                if (overlayAction == OverlayAction::BackToLibrary) pendingStop = true;
                else if (overlayAction == OverlayAction::Reset) { session->reset(); audio.clear(); }
            }

            ImGui::Render();

            SDL_SetRenderDrawColor(renderer, 0x11, 0x12, 0x16, 255); // #111216
            SDL_RenderClear(renderer);
            if (mode == Mode::Playing && session) {
                SDL_Rect dst{};
                const float scaleX = static_cast<float>(outW) / PPU2C02::WIDTH;
                const float scaleY = static_cast<float>(outH) / PPU2C02::HEIGHT;

                // Обычный режим: вся сцена видна целиком, пропорции 256x240
                // сохраняются, свободное место остаётся по краям.
                const float scale = std::min(scaleX, scaleY);
                const int dw = std::max(1, static_cast<int>(std::lround(PPU2C02::WIDTH * scale)));
                const int dh = std::max(1, static_cast<int>(std::lround(PPU2C02::HEIGHT * scale)));
                dst = SDL_Rect{ (outW - dw) / 2, (outH - dh) / 2, dw, dh };
                SDL_RenderCopy(renderer, gameTexture, nullptr, &dst);
            }
            ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
            SDL_RenderPresent(renderer);

            library.collectGarbage(); // безопасно: кадр уже отрисован

            // ---------- смена режима (после отрисовки кадра) ----------
            if (pendingStop && mode == Mode::Playing) stopGame();
            if (pendingLaunch >= 0 && mode == Mode::Library) startGame(static_cast<size_t>(pendingLaunch));

            // ---------- ограничение до ~60 FPS ----------
            nextFrame += frameTicks;
            Uint64 now = SDL_GetPerformanceCounter();
            if (now > nextFrame + frameTicks * 5) {
                nextFrame = now; // сильно отстали - пересинхронизация
            } else {
                while (now < nextFrame) {
                    if ((nextFrame - now) * 1000 / freq >= 2) SDL_Delay(1);
                    now = SDL_GetPerformanceCounter();
                }
            }

            fpsFrames++;
            now = SDL_GetPerformanceCounter();
            if (now - fpsStart >= freq) {
                fps = fpsFrames;
                fpsFrames = 0;
                fpsStart = now;
            }
        }

        session.reset();
        // Library уничтожается здесь (до рендерера) и освобождает все текстуры обложек
    }

    audio.close();
    Controller::shutdownInput();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyTexture(gameTexture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
