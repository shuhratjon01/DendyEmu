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
#include "TouchControls.h"

// ---------------------------------------------------------------------------
// Вывод звука через SDL_QueueAudio (моно, float32, 44100 Гц)
// ---------------------------------------------------------------------------
class AudioOutput {
public:
    static constexpr int kSampleRate = 44100;
    // Максимум сэмплов в очереди (~90 мс). Если больше - новые сэмплы отбрасываются,
    // чтобы звук не отставал от картинки.
#ifdef __ANDROID__
    static constexpr Uint32 kMaxQueuedSamples = 9000;   // у Android больше аппаратный буфер (~200 мс)
    static constexpr Uint16 kDeviceSamples = 2048;
#else
    static constexpr Uint32 kMaxQueuedSamples = 4000;
    static constexpr Uint16 kDeviceSamples = 1024;
#endif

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
        want.samples = kDeviceSamples;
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
#ifndef __ANDROID__
    SDL_SetMainReady(); // на Android main вызывается через SDL_main, SDL уже готов
#endif
    const std::vector<std::string> args = platform::commandLineArgs(argc, argv);

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // чёткие пиксели игры
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");                   // иначе датчик наклона читается как "стрелка вниз"
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");                    // кнопку "Назад" обрабатываем сами
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait PortraitUpsideDown LandscapeLeft LandscapeRight"); // автоповорот
#endif

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        return 1;
    }

#ifdef __ANDROID__
    const Uint32 windowFlags0 = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_RESIZABLE; // полноэкранный режим без панелей
#else
    const Uint32 windowFlags0 = SDL_WINDOW_RESIZABLE;
#endif
    SDL_Window* window = SDL_CreateWindow("Dendy/NES emulator",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1024, 768, windowFlags0);
    if (!window) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dendy/NES emulator", SDL_GetError(), nullptr);
        SDL_Quit();
        return 1;
    }
#ifndef __ANDROID__
    SDL_SetWindowMinimumSize(window, 640, 480);
#else
    SDL_StopTextInput(); // экранная клавиатура появляется только при фокусе на поле ввода ImGui
#endif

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
        // Масштаб интерфейса: на Android рисуем в логических ~540 px по высоте и растягиваем через
        // SDL_RenderSetScale (ImGui работает в логических координатах, мышь/касания делятся на масштаб)
        float uiScale = 1.0f;

        // --- запуск/остановка игры ---
        auto stopGame = [&]() {
            session.reset();      // деструктор освобождает картридж, шину, CPU/PPU/APU
            audio.clear();
            TouchControls::reset();
            Controller::setTouchState(0);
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
            TouchControls::reset();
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
                {
                    SDL_Event ie = e;
                    if (uiScale != 1.0f) {
                        if (e.type == SDL_MOUSEMOTION) {
                            ie.motion.x = static_cast<Sint32>(e.motion.x / uiScale);
                            ie.motion.y = static_cast<Sint32>(e.motion.y / uiScale);
                        } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
                            ie.button.x = static_cast<Sint32>(e.button.x / uiScale);
                            ie.button.y = static_cast<Sint32>(e.button.y / uiScale);
                        }
                    }
                    ImGui_ImplSDL2_ProcessEvent(&ie);
                }
                TouchControls::handleEvent(e); // экранный геймпад (мультитач)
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
                case SDL_MOUSEBUTTONDOWN: {
                    // Касания экрана приходят и как "мышь". Во время игры они не должны вызывать
                    // оверлей на каждом нажатии кнопок геймпада - только касание верхней четверти экрана.
                    const bool fromTouch = (e.type == SDL_MOUSEMOTION ? e.motion.which : e.button.which) == SDL_TOUCH_MOUSEID;
                    if (fromTouch && mode == Mode::Playing) {
                        const int ty = (e.type == SDL_MOUSEMOTION) ? e.motion.y : e.button.y;
                        int wh = 0;
                        SDL_GetWindowSize(window, nullptr, &wh);
                        if (ty > wh / 4) break;
                    }
                    lastMouseMove = SDL_GetTicks();
                    break;
                }
                case SDL_FINGERMOTION:
                    // ImGui не умеет прокручивать перетаскиванием пальца - превращаем свайп одним пальцем
                    // в колесо мыши (только в библиотеке): горизонтально для ленты карточек, вертикально для списка.
                    if (mode == Mode::Library && SDL_GetNumTouchFingers(e.tfinger.touchId) == 1) {
                        int ww = 0, wh = 0;
                        SDL_GetWindowSize(window, &ww, &wh);
                        const float lw = static_cast<float>(ww) / uiScale, lh = static_cast<float>(wh) / uiScale;
                        if (std::fabs(e.tfinger.dx) > std::fabs(e.tfinger.dy))
                            ImGui::GetIO().AddMouseWheelEvent(e.tfinger.dx * lw / 36.0f, 0.0f);
                        else
                            ImGui::GetIO().AddMouseWheelEvent(0.0f, e.tfinger.dy * lh / 90.0f);
                    }
                    break;
                case SDL_KEYDOWN:
                    if (!e.key.repeat) {
                        if (e.key.keysym.sym == SDLK_F11) {
                            const Uint32 windowFlags = SDL_GetWindowFlags(window);
                            const bool isFullscreen = (windowFlags & SDL_WINDOW_FULLSCREEN) != 0;
                            SDL_SetWindowFullscreen(window,
                                isFullscreen ? 0u : SDL_WINDOW_FULLSCREEN_DESKTOP);
                        }
                        else if (e.key.keysym.sym == SDLK_AC_BACK && mode == Mode::Library &&
                                 !ImGui::GetIO().WantTextInput) {
                            running = false; // "Назад" в библиотеке закрывает приложение
                        }
                        else if (mode == Mode::Playing) {
                            if (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_AC_BACK) pendingStop = true;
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

            // Результаты системного выбора файла (Android: диалог асинхронный)
            {
                platform::PickResult pick;
                while (platform::pollPickResult(pick)) {
                    if (pick.kind == platform::FileKind::Rom) {
                        addFromPath(pick.path);
                    } else if (pick.tag >= 0 && static_cast<size_t>(pick.tag) < library.size()) {
                        library.setCover(static_cast<size_t>(pick.tag), pick.path);
                        if (!library.save()) ui.setStatus(library.lastError(), true);
                    }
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
#ifdef __ANDROID__
            int winW = 0, winH = 0;
            SDL_GetWindowSize(window, &winW, &winH);
            // Один масштаб под любой экран: логический размер не меньше 540 x 680 (так помещается
            // раскладка библиотеки и в вертикальном, и в горизонтальном режиме).
            uiScale = std::max(1.0f, std::min(static_cast<float>(winW) / 540.0f, static_cast<float>(winH) / 680.0f));
            SDL_RenderSetScale(renderer, uiScale, uiScale);
#endif
            ImGui_ImplSDLRenderer2_NewFrame();
            ImGui_ImplSDL2_NewFrame();
#ifdef __ANDROID__
            io.DisplaySize = ImVec2(static_cast<float>(winW) / uiScale, static_cast<float>(winH) / uiScale);
#endif
            ImGui::NewFrame();

            int outW = 0, outH = 0;
            SDL_GetRendererOutputSize(renderer, &outW, &outH);
            outW = static_cast<int>(outW / uiScale); // логические единицы (SDL сам умножит на масштаб)
            outH = static_cast<int>(outH / uiScale);

            if (mode == Mode::Library) {
                int launch = ui.draw(library, window);
                if (launch >= 0) pendingLaunch = launch;
            } else if (session) {
                {
                    const uint8_t touch = TouchControls::state();
#ifdef __ANDROID__
                    static uint8_t lastTouch = 0xFF;
                    if (touch != lastTouch) { lastTouch = touch; SDL_Log("DendyEmu: touch buttons=0x%02X", touch); }
#endif
                    Controller::setTouchState(touch);
                }
                session->runFrame();
                audio.queue(session->audioSamples());
                session->clearAudio();
                SDL_UpdateTexture(gameTexture, nullptr, session->frameBuffer(),
                                  PPU2C02::WIDTH * static_cast<int>(sizeof(uint32_t)));

                const bool overlayVisible = (SDL_GetTicks() - lastMouseMove) < 2500;
                // Вызываем каждый кадр, чтобы оверлей мог плавно исчезать после тайм-аута.
                const OverlayAction overlayAction = drawGameOverlay(currentTitle, fps, overlayVisible);
                TouchControls::draw();
#if defined(__ANDROID__) && defined(DENDY_DEBUG_HUD)
                {   // отладка (включается -DDENDY_DEBUG_HUD): fps | кнопки экранного геймпада | то, что прочитал эмулятор
                    char dbg[96];
                    std::snprintf(dbg, sizeof(dbg), "fps %d  touch %02X  polled %02X",
                                  fps, TouchControls::state(), Controller::lastPolledState());
                    ImDrawList* dl = ImGui::GetForegroundDrawList();
                    dl->AddText(ImVec2(9, 9), IM_COL32(0, 0, 0, 255), dbg);
                    dl->AddText(ImVec2(8, 8), IM_COL32(255, 230, 0, 255), dbg);
                }
#endif
                if (overlayAction == OverlayAction::BackToLibrary) pendingStop = true;
                else if (overlayAction == OverlayAction::Reset) { session->reset(); audio.clear(); }
            }

            ImGui::Render();

#ifdef __ANDROID__
            {   // экранная клавиатура для полей ввода ImGui (поиск, переименование)
                static bool textInputOn = false;
                const bool want = ImGui::GetIO().WantTextInput;
                if (want != textInputOn) {
                    textInputOn = want;
                    if (want) SDL_StartTextInput(); else SDL_StopTextInput();
                }
            }
#endif

            SDL_SetRenderDrawColor(renderer, 0x11, 0x12, 0x16, 255); // #111216
            SDL_RenderClear(renderer);
            if (mode == Mode::Playing && session) {
                // Положение картинки зависит от ориентации (в вертикальном режиме геймпад снизу)
                const TouchControls::Rect gr = TouchControls::gameRect(
                    static_cast<float>(outW), static_cast<float>(outH), PPU2C02::WIDTH, PPU2C02::HEIGHT);
                SDL_Rect dst{ gr.x, gr.y, gr.w, gr.h };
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
#ifdef __ANDROID__
                if (mode == Mode::Playing) SDL_Log("DendyEmu: FPS %d", fps);
#endif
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
