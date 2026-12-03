#include "LibraryUI.h"

#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <string>
#include <initializer_list>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#include "Controller.h"
#include "Library.h"
#include "Platform.h"

namespace {

    // ---------------------------------------------------------------------------
    // Палитра: Midnight Blue / Electric Blue / Soft Indigo / Glass / Crisp White
    // ---------------------------------------------------------------------------
    constexpr uint32_t kColBgDeep = 0x060A15; // глубокий тёмно-синий фон
    constexpr uint32_t kColCard = 0x0F172B; // карточка игры
    constexpr uint32_t kColCardHover = 0x15203C; // карточка при наведении
    constexpr uint32_t kColBorder = 0x263863; // рамка карточек и панелей
    constexpr uint32_t kColAccent = 0x2872F5; // основной синий цвет кнопок
    constexpr uint32_t kColAccentHi = 0x4588FF; // подсветка синих кнопок при наведении
    constexpr uint32_t kColAccentDn = 0x1B5AC9; // нажатие синих кнопок
    constexpr uint32_t kColDanger = 0xE5534B; // красный цвет для удаления
    constexpr uint32_t kColBtn = 0x162038; // вторичные кнопки
    constexpr uint32_t kColInput = 0x0B1224; // поле поиска

    constexpr float kPi = 3.14159265f;

    ImVec4 hex(uint32_t c, float a = 1.0f) {
        return ImVec4(static_cast<float>((c >> 16) & 0xFF) / 255.0f,
            static_cast<float>((c >> 8) & 0xFF) / 255.0f,
            static_cast<float>(c & 0xFF) / 255.0f, a);
    }

    ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) {
        return ImVec4(a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t);
    }

    // Цвет с учётом текущей прозрачности стиля (для виджетов внутри окон)
    ImU32 U32(const ImVec4& c) {
        return ImGui::GetColorU32(c);
    }

    // Цвет без учёта прозрачности стиля (для слоёв переднего плана: заставка, сцена запуска)
    ImU32 C32(const ImVec4& c) {
        return ImGui::ColorConvertFloat4ToU32(c);
    }

    ImVec2 operator+(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x + b.x, a.y + b.y); }
    ImVec2 operator-(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x - b.x, a.y - b.y); }

    const ImVec4 kTextColor = ImVec4(0.95f, 0.97f, 1.00f, 1.0f);
    const ImVec4 kMutedColor = ImVec4(0.56f, 0.63f, 0.77f, 1.0f);

    ImFont* g_fontRegular = nullptr;
    ImFont* g_fontBold = nullptr;
    ImFont* g_fontTitle = nullptr;
    ImFont* g_fontHero = nullptr;

#ifdef _WIN32
    // Звук запуска MP3. MCI воспроизводит его асинхронно, а библиотека
    // ждёт окончания воспроизведения перед передачей ROM в main.
    struct LaunchSoundState {
        bool active = false;
        std::wstring alias = L"DendyLaunchUiSound";
    };

    std::wstring utf8ToWide(const std::string& value) {
        if (value.empty()) return {};
        const int count = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
        if (count <= 1) return {};
        std::wstring result(static_cast<size_t>(count), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), count);
        result.resize(static_cast<size_t>(count - 1));
        return result;
    }

    std::string findLaunchMp3() {
        char* basePath = SDL_GetBasePath();
        std::string found;
        if (basePath) {
            std::string prefix;
            for (int level = 0; level <= 6 && found.empty(); ++level) {
                const std::string candidate = std::string(basePath) + prefix + "assets/Deck UI Show Modal.mp3";
                std::ifstream file(candidate, std::ios::binary);
                if (file.good()) found = candidate;
                prefix += "../";
            }
            SDL_free(basePath);
        }
        if (found.empty()) {
            std::string prefix;
            for (int level = 0; level <= 6 && found.empty(); ++level) {
                const std::string candidate = prefix + "assets/Deck UI Show Modal.mp3";
                std::ifstream file(candidate, std::ios::binary);
                if (file.good()) found = candidate;
                prefix += "../";
            }
        }
        return found;
    }

    LaunchSoundState& launchSoundState() {
        static LaunchSoundState state;
        return state;
    }

    void startLaunchSound() {
        LaunchSoundState& state = launchSoundState();
        if (state.active) {
            mciSendStringW((L"stop " + state.alias).c_str(), nullptr, 0, nullptr);
            mciSendStringW((L"close " + state.alias).c_str(), nullptr, 0, nullptr);
            state.active = false;
        }
        const std::string path = findLaunchMp3();
        if (path.empty()) {
            std::fprintf(stderr, "[UI audio] Cannot find assets/Deck UI Show Modal.mp3\n");
            return;
        }
        const std::wstring widePath = utf8ToWide(path);
        if (widePath.empty()) {
            std::fprintf(stderr, "[UI audio] Cannot convert MP3 path to Unicode\n");
            return;
        }
        const std::wstring openCommand = L"open \"" + widePath + L"\" type mpegvideo alias " + state.alias;
        MCIERROR error = mciSendStringW(openCommand.c_str(), nullptr, 0, nullptr);
        if (error != 0) {
            wchar_t message[256]{};
            mciGetErrorStringW(error, message, 256);
            std::fwprintf(stderr, L"[UI audio] MP3 open failed: %ls\n", message);
            return;
        }
        const std::wstring playCommand = L"play " + state.alias;
        error = mciSendStringW(playCommand.c_str(), nullptr, 0, nullptr);
        if (error != 0) {
            wchar_t message[256]{};
            mciGetErrorStringW(error, message, 256);
            std::fwprintf(stderr, L"[UI audio] MP3 play failed: %ls\n", message);
            mciSendStringW((L"close " + state.alias).c_str(), nullptr, 0, nullptr);
            return;
        }
        state.active = true;
        std::fprintf(stderr, "[UI audio] Launch MP3 started\n");
    }

    bool isLaunchSoundPlaying() {
        LaunchSoundState& state = launchSoundState();
        wchar_t mode[64]{};
        const std::wstring command = L"status " + state.alias + L" mode";
        if (mciSendStringW(command.c_str(), mode, 64, nullptr) != 0) return false;
        if (wcscmp(mode, L"playing") == 0) return true;
        mciSendStringW((L"close " + state.alias).c_str(), nullptr, 0, nullptr);
        state.active = false;
        return false;
    }
#else
    void startLaunchSound() {}
    bool isLaunchSoundPlaying() { return false; }
#endif

    // Короткий UI-звук навигации. Ищем assets как рядом с exe,
    // так и в корне проекта (exe обычно лежит в out/build/x64-Release).
    void playNavigationSound() {
        struct NavigationSound {
            SDL_AudioDeviceID device = 0;
            SDL_AudioSpec spec{};
            Uint8* data = nullptr;
            Uint32 length = 0;
            bool attempted = false;
        };
        static NavigationSound sound;

        if (!sound.attempted) {
            sound.attempted = true;

            if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
                if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
                    std::fprintf(stderr, "[UI audio] SDL_InitSubSystem failed: %s\n", SDL_GetError());
                    return;
                }
            }

            // Сначала путь от exe, затем несколько уровней вверх до корня проекта.
            char* basePath = SDL_GetBasePath();
            if (basePath) {
                std::string prefix;
                for (int level = 0; level <= 5 && !sound.data; ++level) {
                    const std::string candidate = std::string(basePath) + prefix + "assets/deck_ui_navigation.wav";
                    if (SDL_LoadWAV(candidate.c_str(), &sound.spec, &sound.data, &sound.length)) {
                        std::fprintf(stderr, "[UI audio] Loaded: %s\n", candidate.c_str());
                        break;
                    }
                    prefix += "../";
                }
                SDL_free(basePath);
            }

            // Fallback: путь относительно текущей рабочей директории.
            if (!sound.data) {
                std::string prefix;
                for (int level = 0; level <= 5 && !sound.data; ++level) {
                    const std::string candidate = prefix + "assets/deck_ui_navigation.wav";
                    if (SDL_LoadWAV(candidate.c_str(), &sound.spec, &sound.data, &sound.length)) {
                        std::fprintf(stderr, "[UI audio] Loaded: %s\n", candidate.c_str());
                        break;
                    }
                    prefix += "../";
                }
            }

            if (!sound.data || sound.length == 0) {
                std::fprintf(stderr, "[UI audio] Cannot find assets/deck_ui_navigation.wav: %s\n", SDL_GetError());
                return;
            }

            // Разрешаем SDL подобрать близкий поддерживаемый формат устройства.
            SDL_AudioSpec obtained{};
            sound.device = SDL_OpenAudioDevice(nullptr, 0, &sound.spec, &obtained,
                SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE | SDL_AUDIO_ALLOW_FORMAT_CHANGE);
            if (!sound.device) {
                std::fprintf(stderr, "[UI audio] SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
                SDL_FreeWAV(sound.data);
                sound.data = nullptr;
                sound.length = 0;
                return;
            }

            // Если формат WAV отличается от формата устройства, конвертируем один раз.
            if (obtained.freq != sound.spec.freq || obtained.format != sound.spec.format || obtained.channels != sound.spec.channels) {
                SDL_AudioCVT cvt{};
                const int needed = SDL_BuildAudioCVT(&cvt, sound.spec.format, sound.spec.channels, sound.spec.freq,
                    obtained.format, obtained.channels, obtained.freq);
                if (needed < 0) {
                    std::fprintf(stderr, "[UI audio] SDL_BuildAudioCVT failed: %s\n", SDL_GetError());
                    SDL_CloseAudioDevice(sound.device);
                    sound.device = 0;
                    SDL_FreeWAV(sound.data);
                    sound.data = nullptr;
                    sound.length = 0;
                    return;
                }
                if (needed > 0) {
                    cvt.len = static_cast<int>(sound.length);
                    Uint8* converted = static_cast<Uint8*>(SDL_malloc(static_cast<size_t>(cvt.len) * static_cast<size_t>(cvt.len_mult)));
                    if (!converted) {
                        SDL_CloseAudioDevice(sound.device);
                        sound.device = 0;
                        SDL_FreeWAV(sound.data);
                        sound.data = nullptr;
                        sound.length = 0;
                        return;
                    }
                    std::memcpy(converted, sound.data, sound.length);
                    cvt.buf = converted;
                    if (SDL_ConvertAudio(&cvt) == 0) {
                        SDL_FreeWAV(sound.data);
                        sound.data = converted;
                        sound.length = static_cast<Uint32>(cvt.len_cvt);
                    } else {
                        SDL_free(converted);
                        std::fprintf(stderr, "[UI audio] SDL_ConvertAudio failed: %s\n", SDL_GetError());
                    }
                }
            }
            SDL_PauseAudioDevice(sound.device, 0);
        }

        if (!sound.device || !sound.data || sound.length == 0) return;
        SDL_ClearQueuedAudio(sound.device);
        if (SDL_QueueAudio(sound.device, sound.data, sound.length) != 0) {
            std::fprintf(stderr, "[UI audio] SDL_QueueAudio failed: %s\n", SDL_GetError());
        }
    }

    uint32_t hashString(const std::string& s) {
        uint32_t h = 2166136261u;
        for (unsigned char c : s) {
            h ^= c;
            h *= 16777619u;
        }
        return h;
    }

    // Нижний регистр для ASCII, Latin-1 и кириллицы (UTF-8) - для поиска без учёта регистра
    std::string utf8Lower(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) {
                out += static_cast<char>(std::tolower(c));
                i++;
            }
            else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
                uint32_t cp = (static_cast<uint32_t>(c & 0x1F) << 6) |
                              (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
                if (cp >= 0x410 && cp <= 0x42F)      cp += 0x20;  // А-Я
                else if (cp == 0x401)                cp = 0x451;  // Ё
                else if (cp >= 0x402 && cp <= 0x40F) cp += 0x50;
                else if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 0x20; // Latin-1
                out += static_cast<char>(0xC0 | (cp >> 6));
                out += static_cast<char>(0x80 | (cp & 0x3F));
                i += 2;
            }
            else {
                out += s[i];
                i++;
            }
        }
        return out;
    }

    // Однострочное название: если не влезает в maxW - обрезается с "..." по границе символа UTF-8.
    // Вызывать при установленном шрифте, которым будет рисоваться текст.
    std::string ellipsize(const std::string& s, float maxW) {
        if (ImGui::CalcTextSize(s.c_str()).x <= maxW) return s;
        size_t end = s.size();
        while (end > 0) {
            do { --end; } while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80);
            const std::string t = s.substr(0, end) + "...";
            if (ImGui::CalcTextSize(t.c_str()).x <= maxW) return t;
        }
        return "...";
    }

    bool fileReadable(const std::string& p) {
        std::ifstream f(p, std::ios::binary);
        return static_cast<bool>(f);
    }

    // ---------------------------------------------------------------------------
    // Единая система анимационных кривых (никаких линейных движений)
    // ---------------------------------------------------------------------------
    float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
    float lerpf(float a, float b, float t) { return a + (b - a) * t; }
    // Доля прогресса t внутри отрезка [a, b] секунд
    float seg(float t, float a, float b) { return clamp01((t - a) / (b - a)); }
    float easeOutCubic(float x) { x = clamp01(x); const float y = 1.0f - x; return 1.0f - y * y * y; }
    float easeInCubic(float x) { x = clamp01(x); return x * x * x; }
    float easeOutExpo(float x) { x = clamp01(x); return x >= 1.0f ? 1.0f : 1.0f - std::pow(2.0f, -10.0f * x); }
    float easeInOutCubic(float x) {
        x = clamp01(x);
        return x < 0.5f ? 4.0f * x * x * x : 1.0f - std::pow(-2.0f * x + 2.0f, 3.0f) * 0.5f;
    }

    // Плавное состояние (hover и т.п.): хранится в ImGuiStorage, движется за dur секунд
    float stepState(ImGuiStorage* st, ImGuiID id, bool on, float dur) {
        float t = st->GetFloat(id, 0.0f);
        t += (on ? 1.0f : -1.0f) * ImGui::GetIO().DeltaTime / dur;
        t = clamp01(t);
        st->SetFloat(id, t);
        return t;
    }

    // Скруглённый прямоугольник с горизонтальным градиентом (края - сплошные скруглённые «шапки»)
    void fillGradientH(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float r, ImU32 cL, ImU32 cR) {
        r = std::min(r, 0.5f * std::min(p1.x - p0.x, p1.y - p0.y));
        dl->AddRectFilled(p0, ImVec2(p0.x + 2.0f * r, p1.y), cL, r, ImDrawFlags_RoundCornersLeft);
        dl->AddRectFilled(ImVec2(p1.x - 2.0f * r, p0.y), p1, cR, r, ImDrawFlags_RoundCornersRight);
        dl->AddRectFilledMultiColor(ImVec2(p0.x + r, p0.y), ImVec2(p1.x - r, p1.y), cL, cR, cR, cL);
    }

    // ---------------------------------------------------------------------------
    // Иконки через ImDrawList
    // ---------------------------------------------------------------------------
    void iconGamepad(ImDrawList* dl, float x, float y, float size, ImU32 color, ImU32 detail) {
        const float w = size;
        const float h = size * 0.62f;
        const float cy = y + size * 0.5f;
        const float p0y = cy - h * 0.5f;
        const float p1y = cy + h * 0.5f;
        const float k = size / 24.0f;

        dl->AddRectFilled(ImVec2(x, p0y), ImVec2(x + w, p1y), color, h * 0.45f);
        const float dcx = x + w * 0.28f;
        dl->AddLine(ImVec2(dcx - 3.5f * k, cy), ImVec2(dcx + 3.5f * k, cy), detail, 1.8f * k);
        dl->AddLine(ImVec2(dcx, cy - 3.5f * k), ImVec2(dcx, cy + 3.5f * k), detail, 1.8f * k);
        dl->AddCircleFilled(ImVec2(x + w * 0.70f, cy - 2.0f * k), 1.8f * k, detail);
        dl->AddCircleFilled(ImVec2(x + w * 0.78f, cy + 2.0f * k), 1.8f * k, detail);
    }

    // Лупа; (cx, cy) - центр иконки, scale - масштаб появления
    void iconSearch(ImDrawList* dl, float cx, float cy, float size, float scale, ImU32 color) {
        const float sz = size * scale;
        const float x = cx - sz * 0.5f;
        const float y = cy - sz * 0.5f;
        const float r = sz * 0.34f;
        const float ccx = x + r + 2.0f * scale;
        const float ccy = y + r + 2.0f * scale;
        dl->AddCircle(ImVec2(ccx, ccy), r, color, 20, 2.0f * scale);
        const float ang = 0.785398f;
        const float sx = ccx + std::cos(ang) * r;
        const float sy = ccy + std::sin(ang) * r;
        dl->AddLine(ImVec2(sx, sy), ImVec2(sx + sz * 0.34f, sy + sz * 0.34f), color, 2.2f * scale);
    }

    // Три точки; angle - поворот (0 - вертикально, pi/2 - горизонтально)
    void iconDots(ImDrawList* dl, float cx, float cy, float angle, ImU32 color) {
        const float s = std::sin(angle);
        const float c = std::cos(angle);
        for (int i = -1; i <= 1; ++i) {
            const float oy = 6.0f * static_cast<float>(i);
            dl->AddCircleFilled(ImVec2(cx - oy * s, cy + oy * c), 2.1f, color);
        }
    }

    // ---------------------------------------------------------------------------
    // Обложка (или карточка-заглушка) в произвольном прямоугольнике произвольного списка отрисовки
    // ---------------------------------------------------------------------------
    void coverAt(ImDrawList* dl, ImVec2 p0, float width, float height,
        SDL_Texture* tex, int texW, int texH, const std::string& title, float zoom, bool fg) {
        constexpr float kRound = 14.0f;
        const ImVec2 p1(p0.x + width, p0.y + height);
        auto col = [&](const ImVec4& c) { return fg ? C32(c) : U32(c); };

        if (tex && texW > 0 && texH > 0) {
            dl->AddRectFilled(p0, p1, col(hex(0x0B1020)), kRound);
            const float boxAspect = width / height;
            const float imgAspect = static_cast<float>(texW) / static_cast<float>(texH);
            const ImU32 white = col(ImVec4(1, 1, 1, 1));
            if (std::fabs(imgAspect / boxAspect - 1.0f) <= 0.30f) {
                ImVec2 uv0(0, 0), uv1(1, 1);
                if (imgAspect > boxAspect) {
                    const float vis = boxAspect / imgAspect;
                    uv0.x = (1.0f - vis) * 0.5f;
                    uv1.x = 1.0f - uv0.x;
                }
                else {
                    const float vis = imgAspect / boxAspect;
                    uv0.y = (1.0f - vis) * 0.5f;
                    uv1.y = 1.0f - uv0.y;
                }
                // плавное увеличение масштаба обложки (hover): обрезаем края UV
                if (zoom > 1.0001f) {
                    const float inset = (1.0f - 1.0f / zoom) * 0.5f;
                    const float dx = (uv1.x - uv0.x) * inset;
                    const float dy = (uv1.y - uv0.y) * inset;
                    uv0.x += dx; uv1.x -= dx;
                    uv0.y += dy; uv1.y -= dy;
                }
                dl->AddImageRounded(reinterpret_cast<ImTextureID>(tex), p0, p1, uv0, uv1, white, kRound);
            }
            else {
                const float s = std::min(width / texW, height / texH);
                const ImVec2 isz(texW * s, texH * s);
                const ImVec2 ip0(p0.x + (width - isz.x) * 0.5f, p0.y + (height - isz.y) * 0.5f);
                dl->AddImageRounded(reinterpret_cast<ImTextureID>(tex), ip0,
                    ImVec2(ip0.x + isz.x, ip0.y + isz.y), ImVec2(0, 0), ImVec2(1, 1), white, 10.0f);
            }
        }
        else {
            const float hue = static_cast<float>(hashString(title) % 360u) / 360.0f;
            float r, gg, b;
            ImGui::ColorConvertHSVtoRGB(hue, 0.45f, 0.36f, r, gg, b);
            const ImVec4 top(r, gg, b, 1.0f);
            ImGui::ColorConvertHSVtoRGB(hue, 0.55f, 0.14f, r, gg, b);
            const ImVec4 bottom(r, gg, b, 1.0f);

            const int bands = 24;
            const float baseY = std::floor(p0.y);
            const float totalH = std::floor(height);
            for (int i = 0; i < bands; ++i) {
                const float y0 = baseY + std::floor(totalH * static_cast<float>(i) / bands);
                const float y1 = (i == bands - 1) ? baseY + totalH
                    : baseY + std::floor(totalH * static_cast<float>(i + 1) / bands) + 1.0f;
                const ImVec4 c = mix(top, bottom, (static_cast<float>(i) + 0.5f) / bands);
                ImDrawFlags fl = ImDrawFlags_RoundCornersNone;
                float rd = 0.0f;
                if (i == 0) { fl = ImDrawFlags_RoundCornersTop;    rd = kRound; }
                else if (i == bands - 1) { fl = ImDrawFlags_RoundCornersBottom; rd = kRound; }
                dl->AddRectFilled(ImVec2(p0.x, y0), ImVec2(p1.x, y1), col(c), rd, fl);
            }

            ImFont* font = g_fontBold ? g_fontBold : ImGui::GetFont();
            const float fs = font->FontSize * 1.2f;
            const float wrap = width - 28.0f;
            const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, wrap, title.c_str());
            const float ty = std::max(p0.y + 14.0f, p0.y + (height - ts.y) * 0.5f);
            dl->PushClipRect(ImVec2(p0.x + 8.0f, p0.y + 8.0f), ImVec2(p1.x - 8.0f, p1.y - 8.0f), true);
            dl->AddText(font, fs, ImVec2(p0.x + 14.0f, ty), col(ImVec4(1, 1, 1, 0.95f)), title.c_str(), nullptr, wrap);
            dl->PopClipRect();
        }

        dl->AddRect(p0, p1, col(ImVec4(1.0f, 1.0f, 1.0f, 0.12f)), kRound, 0, 1.0f);
    }

    // ---------------------------------------------------------------------------
    // Универсальная кнопка: плавное наведение (200 мс), перелив градиента, блик, «сборка» из света
    // ---------------------------------------------------------------------------
    enum class BtnKind { Primary, Secondary, Danger, PillPrimary };

    // reveal < 1: кнопка «формируется» из центра (карточки при появлении)
    bool styledButton(const char* label,
        float width,
        float height,
        BtnKind kind,
        float rounding = 10.0f,
        bool drawPlayIcon = false,
        float reveal = 1.0f) {
        const ImGuiID id = ImGui::GetID(label);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (width <= 0.0f) width = ImGui::GetContentRegionAvail().x;

        const bool pressed = ImGui::InvisibleButton(label, ImVec2(width, height));
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        ImGuiStorage* st = ImGui::GetStateStorage();
        const float dt = ImGui::GetIO().DeltaTime;
        const float t = easeOutCubic(stepState(st, id, hovered, 0.18f)); // hover 160-220 мс

        const bool primary = (kind == BtnKind::Primary || kind == BtnKind::PillPrimary);

        // Блик: запускается при наведении, плюс редкий фоновый блик у основных кнопок
        float sheen = 0.0f;
        if (primary) {
            const ImGuiID sheenId = id + 0x2A5Fu;
            const ImGuiID hovId = id + 0x71C3u;
            float sp = st->GetFloat(sheenId, 0.0f);
            const bool wasHov = st->GetFloat(hovId, 0.0f) > 0.5f;
            if (hovered && !wasHov && sp <= 0.0f) sp = 0.001f;
            st->SetFloat(hovId, hovered ? 1.0f : 0.0f);
            if (sp > 0.0f) {
                sp += dt / 0.6f;
                if (sp >= 1.0f) sp = 0.0f;
            }
            st->SetFloat(sheenId, sp);
            sheen = sp;
            if (sheen <= 0.0f) {
                const float tt = static_cast<float>(std::fmod(ImGui::GetTime() + static_cast<double>(id % 97u) * 0.09, 9.0));
                const float idle = tt / 0.9f;
                if (idle < 1.0f) sheen = idle;
            }
        }

        ImVec4 fill, border, text;
        switch (kind) {
        case BtnKind::Primary:
        case BtnKind::PillPrimary:
            fill = mix(hex(kColAccent), hex(kColAccentHi), t);
            if (held) fill = hex(kColAccentDn);
            border = mix(hex(0x6BA4FF, 0.45f), hex(0x94BEFF, 0.85f), t);
            text = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
            break;
        case BtnKind::Danger:
            fill = mix(hex(kColBtn, 0.90f), hex(0x3B1B22, 0.96f), t);
            if (held) fill = hex(0x2B1218, 0.98f);
            border = mix(hex(kColDanger, 0.35f), hex(kColDanger, 0.85f), t);
            text = mix(hex(0xE87A74), hex(0xFF9690), t);
            break;
        case BtnKind::Secondary:
        default:
            fill = mix(hex(kColBtn, 0.85f), hex(0x233154, 0.95f), t);
            if (held) fill = hex(0x141C33, 0.98f);
            border = mix(hex(kColBorder, 0.70f), hex(0x46639E, 0.95f), t);
            text = mix(ImVec4(0.86f, 0.90f, 0.97f, 1.0f), ImVec4(1.0f, 1.0f, 1.0f, 1.0f), t);
            break;
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p1(pos.x + width, pos.y + height);

        const bool clipped = reveal < 0.999f;
        if (clipped) {
            const float rw = width * std::max(0.02f, reveal);
            dl->PushClipRect(ImVec2(pos.x + (width - rw) * 0.5f - 3.0f, pos.y - 6.0f),
                ImVec2(pos.x + (width + rw) * 0.5f + 3.0f, p1.y + 6.0f), true);
        }

        if (primary) {
            dl->AddRect(ImVec2(pos.x - 1.0f, pos.y - 1.0f),
                ImVec2(p1.x + 1.0f, p1.y + 1.0f),
                U32(hex(kColAccent, 0.24f + 0.20f * t)), rounding + 1.0f, 0, 2.0f);

            // Перелив градиента: цвета левого и правого краёв медленно «дышат»
            const float w1 = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 0.9f);
            ImVec4 cL = mix(mix(hex(kColAccent), hex(0x3E86FF), w1), hex(kColAccentHi), t * 0.85f);
            ImVec4 cR = mix(mix(hex(0x1F5FE0), hex(kColAccent), 1.0f - w1), hex(0x5B97FF), t * 0.85f);
            if (held) cL = cR = hex(kColAccentDn);
            fillGradientH(dl, pos, p1, rounding, U32(cL), U32(cR));
            dl->AddRect(pos, p1, U32(border), rounding, 0, 1.0f);

            // Световой блик по диагонали
            if (sheen > 0.0f && sheen < 1.0f) {
                const float e = easeInOutCubic(sheen);
                const float cx = lerpf(pos.x - 30.0f, p1.x + 30.0f, e);
                const float fade = std::sin(sheen * kPi);
                const float skew = height * 0.35f;
                dl->PushClipRect(ImVec2(pos.x + rounding * 0.35f, pos.y + 2.0f),
                    ImVec2(p1.x - rounding * 0.35f, p1.y - 2.0f), true);
                for (int k = 0; k < 3; ++k) {
                    const float hw = (7.0f + 8.0f * static_cast<float>(k));
                    const float a = (0.20f - 0.055f * static_cast<float>(k)) * fade;
                    dl->AddQuadFilled(ImVec2(cx - hw + skew, pos.y), ImVec2(cx + hw + skew, pos.y),
                        ImVec2(cx + hw - skew, p1.y), ImVec2(cx - hw - skew, p1.y),
                        U32(ImVec4(1, 1, 1, a)));
                }
                dl->PopClipRect();
            }
        }
        else {
            dl->AddRectFilled(pos, p1, U32(fill), rounding);
            dl->AddRect(pos, p1, U32(border), rounding, 0, 1.0f);
        }

        const char* labelEnd = std::strstr(label, "##");
        const ImVec2 ts = ImGui::CalcTextSize(label, labelEnd);

        if (drawPlayIcon) {
            const float triW = 9.0f;
            const float gap = 8.0f;
            const float totalW = triW + gap + ts.x;
            const float startX = pos.x + (width - totalW) * 0.5f;
            const float cy = pos.y + height * 0.5f;
            dl->AddTriangleFilled(
                ImVec2(startX, cy - 5.0f),
                ImVec2(startX, cy + 5.0f),
                ImVec2(startX + triW, cy),
                U32(text));
            dl->AddText(ImVec2(startX + triW + gap, pos.y + (height - ts.y) * 0.5f),
                U32(text), label, labelEnd);
        }
        else {
            dl->AddText(ImVec2(pos.x + (width - ts.x) * 0.5f, pos.y + (height - ts.y) * 0.5f),
                U32(text), label, labelEnd);
        }

        if (clipped) dl->PopClipRect();
        return pressed;
    }

} // namespace

// ---------------------------------------------------------------------------
// Шрифты и тема
// ---------------------------------------------------------------------------
void LibraryUI::setupFonts(ImGuiIO& io) {
    const char* root = std::getenv("SystemRoot");
    const std::string dir = std::string(root ? root : "C:\\Windows") + "\\Fonts\\";
    const ImWchar* ranges = io.Fonts->GetGlyphRangesCyrillic();

    auto firstExisting = [&](std::initializer_list<const char*> names) -> std::string {
        for (const char* n : names) {
            const std::string path = dir + n;
            if (fileReadable(path)) return path;
        }
        return {};
        };

    const std::string regular = firstExisting({ "segoeui.ttf", "arial.ttf", "tahoma.ttf" });
    const std::string semibold = firstExisting({ "seguisb.ttf", "segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf" });
    const std::string bold = firstExisting({ "segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf" });

    ImFontConfig cfg{};
    cfg.OversampleH = 3;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = false;
    cfg.RasterizerMultiply = 1.05f;

    if (!regular.empty()) {
        g_fontRegular = io.Fonts->AddFontFromFileTTF(regular.c_str(), 18.0f, &cfg, ranges);
        if (!semibold.empty()) {
            ImFontConfig medCfg = cfg;
            g_fontBold = io.Fonts->AddFontFromFileTTF(semibold.c_str(), 18.5f, &medCfg, ranges);
        }
        if (!g_fontBold && !bold.empty()) {
            ImFontConfig boldCfg = cfg;
            g_fontBold = io.Fonts->AddFontFromFileTTF(bold.c_str(), 18.5f, &boldCfg, ranges);
        }
        if (!bold.empty()) {
            ImFontConfig titleCfg = cfg;
            g_fontTitle = io.Fonts->AddFontFromFileTTF(bold.c_str(), 22.0f, &titleCfg, ranges);
            ImFontConfig heroCfg = cfg;
            heroCfg.OversampleH = 2;
            g_fontHero = io.Fonts->AddFontFromFileTTF(bold.c_str(), 46.0f, &heroCfg, ranges); // заставка и сцена запуска
        }
    }

    if (!g_fontRegular) g_fontRegular = io.Fonts->AddFontDefault();
    if (!g_fontBold)    g_fontBold = g_fontRegular;
    if (!g_fontTitle)   g_fontTitle = g_fontBold;
    if (!g_fontHero)    g_fontHero = g_fontTitle;
    io.FontDefault = g_fontRegular;
}

void LibraryUI::applyTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowRounding = 0.0f;
    s.ChildRounding = 20.0f;
    s.FrameRounding = 14.0f;
    s.PopupRounding = 14.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding = 8.0f;
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.ScrollbarSize = 8.0f;
    s.ItemSpacing = ImVec2(16.0f, 14.0f);
    s.FramePadding = ImVec2(14.0f, 10.0f);
    s.WindowPadding = ImVec2(20.0f, 16.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kTextColor;
    c[ImGuiCol_TextDisabled] = kMutedColor;
    c[ImGuiCol_WindowBg] = hex(kColBgDeep);
    c[ImGuiCol_ChildBg] = hex(kColCard, 0.84f);
    c[ImGuiCol_PopupBg] = hex(0x0E162B, 0.97f);
    c[ImGuiCol_Border] = hex(kColBorder, 0.78f);
    c[ImGuiCol_FrameBg] = hex(kColInput, 0.88f);
    c[ImGuiCol_FrameBgHovered] = hex(0x111B33, 0.94f);
    c[ImGuiCol_FrameBgActive] = hex(0x131E3A, 0.98f);
    c[ImGuiCol_Button] = hex(kColBtn);
    c[ImGuiCol_ButtonHovered] = hex(0x233154);
    c[ImGuiCol_ButtonActive] = hex(0x141C33);
    c[ImGuiCol_Header] = hex(0x1B294A, 0.80f);
    c[ImGuiCol_HeaderHovered] = hex(0x263B6B, 0.95f);
    c[ImGuiCol_HeaderActive] = hex(0x2B74F5, 0.85f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = hex(0x24345C);
    c[ImGuiCol_ScrollbarGrabHovered] = hex(0x364E8A);
    c[ImGuiCol_ScrollbarGrabActive] = hex(kColAccent);
    c[ImGuiCol_TextSelectedBg] = hex(kColAccent, 0.38f);
    c[ImGuiCol_Separator] = hex(kColBorder, 0.55f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.04f, 0.09f, 0.70f);
}

void LibraryUI::setStatus(const std::string& text, bool isError) {
    status_ = text;
    statusIsError_ = isError;
    statusStart_ = SDL_GetTicks();
    statusUntil_ = statusStart_ + 6000;
}

void LibraryUI::handleAddGame(Library& lib, SDL_Window* window) {
    std::string path = platform::openFileDialog(window, platform::FileKind::Rom);
    if (path.empty()) return;
    bool added = false;
    int idx = lib.addRom(path, added);
    if (idx < 0) return;
    const std::string title = lib.at(static_cast<size_t>(idx)).title;
    if (added) {
        if (!lib.save()) setStatus(lib.lastError(), true);
        else setStatus("Добавлено: " + title, false);
    }
    else {
        setStatus("Эта игра уже есть в библиотеке: " + title, false);
    }
}

// ---------------------------------------------------------------------------
// Живой фон: медленные волны, дрейфующие световые пятна, блики, параллакс, лёгкая текстура
// ---------------------------------------------------------------------------
void LibraryUI::drawBackground(float ww, float wh, float time, float zoom) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ctr(wp.x + ww * 0.5f, wp.y + wh * 0.5f);
    auto Z = [&](float x, float y) { return ImVec2(ctr.x + (x - ctr.x) * zoom, ctr.y + (y - ctr.y) * zoom); };

    const bool full = fxFull_;
    const float px = full ? parX_ : 0.0f;
    const float py = full ? parY_ : 0.0f;

    // Основа - вертикально-диагональный градиент (при "приближении камеры" слегка увеличена)
    {
        const ImVec2 a = Z(wp.x, wp.y);
        const ImVec2 b = Z(wp.x + ww, wp.y + wh);
        dl->AddRectFilledMultiColor(a, b,
            U32(hex(0x091124)), U32(hex(0x0C1833)), U32(hex(0x050812)), U32(hex(0x091329)));
    }

    // Широкие полупрозрачные диагональные формы (глубина)
    {
        const int bands = full ? 3 : 2;
        for (int i = 0; i < bands; ++i) {
            const float drift = std::sin(time * 0.045f + static_cast<float>(i) * 1.7f) * ww * 0.04f;
            const float x0 = wp.x + ww * (0.12f + 0.30f * static_cast<float>(i)) + drift - px * 10.0f;
            const float bw = ww * (0.16f + 0.04f * static_cast<float>(i));
            const float skew = wh * 0.55f;
            for (int layer = 0; layer < 2; ++layer) {
                const float grow = (layer == 0) ? 0.0f : -bw * 0.28f;
                const float a = (layer == 0) ? 0.030f : 0.022f;
                dl->AddQuadFilled(
                    Z(x0 - grow, wp.y), Z(x0 + bw + grow, wp.y),
                    Z(x0 + bw + grow - skew, wp.y + wh), Z(x0 - grow - skew, wp.y + wh),
                    U32(hex(0x2F6BFF, a)));
            }
        }
    }

    // Световые пятна (едва заметное голубое свечение), медленно «дышат» и дрейфуют
    {
        const float breathe = 1.0f + 0.10f * std::sin(time * 0.35f);
        const int steps = full ? 7 : 5;
        const ImVec2 c1 = Z(wp.x + ww * 0.14f + std::sin(time * 0.13f) * ww * 0.03f - px * 18.0f,
                            wp.y + wh * 0.05f + std::cos(time * 0.11f) * wh * 0.03f - py * 18.0f);
        const ImVec2 c2 = Z(wp.x + ww * 0.90f + std::cos(time * 0.10f) * ww * 0.03f - px * 18.0f,
                            wp.y + wh * 0.98f + std::sin(time * 0.12f) * wh * 0.03f - py * 18.0f);
        for (int i = steps; i >= 1; --i) {
            const float ratio = static_cast<float>(i) / static_cast<float>(steps);
            dl->AddCircleFilled(c1, ww * 0.34f * ratio * breathe * zoom,
                U32(hex(0x1E60DC, 0.055f * ratio)), full ? 52 : 36);
            dl->AddCircleFilled(c2, ww * 0.38f * ratio * breathe * zoom,
                U32(hex(0x2572FF, 0.065f * ratio)), full ? 52 : 36);
        }
    }

    const int steps = full ? 56 : 28;

    // Волна 1 (слева) + скользящий по ней блик
    {
        std::vector<ImVec2> pts;
        pts.reserve(static_cast<size_t>(steps) + 1);
        const float phase = std::sin(time * 0.06f) * 0.30f;
        for (int s = 0; s <= steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const float py2 = wp.y + t * wh - py * 30.0f;
            const float px2 = wp.x + ww * (0.05f + 0.19f * std::sin(t * kPi * 1.15f - 0.35f + phase)) - px * 30.0f;
            pts.push_back(Z(px2, py2));
        }
        const float hl = std::fmod(time * 0.045f, 1.0f);
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            dl->AddLine(pts[i], pts[i + 1], U32(hex(0x3B82FF, 0.18f)), 2.6f);
            dl->AddLine(ImVec2(pts[i].x + 14.0f, pts[i].y), ImVec2(pts[i + 1].x + 14.0f, pts[i + 1].y),
                U32(hex(0x1E56C7, 0.11f)), 6.0f);
            if (full) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float d = t - hl;
                const float g = std::exp(-(d * d) / (2.0f * 0.05f * 0.05f));
                if (g > 0.03f) dl->AddLine(pts[i], pts[i + 1], U32(hex(0x9CC4FF, 0.55f * g)), 3.2f);
            }
        }
    }

    // Волна 2 (справа внизу) + блик, идущий навстречу
    {
        std::vector<ImVec2> pts;
        pts.reserve(static_cast<size_t>(steps) + 1);
        const float phase = std::sin(time * 0.05f) * 0.20f;
        for (int s = 0; s <= steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const float px2 = wp.x + ww * (0.48f + t * 0.52f) - px * 30.0f;
            const float py2 = wp.y + wh * (0.99f - 0.28f * std::sin(t * kPi * 0.92f + phase)) - py * 30.0f;
            pts.push_back(Z(px2, py2));
        }
        const float hl = 1.0f - std::fmod(time * 0.038f + 0.4f, 1.0f);
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            dl->AddLine(pts[i], pts[i + 1], U32(hex(0x4D94FF, 0.28f)), 2.4f);
            dl->AddLine(ImVec2(pts[i].x, pts[i].y + 9.0f), ImVec2(pts[i + 1].x, pts[i + 1].y + 9.0f),
                U32(hex(0x2562D8, 0.15f)), 7.0f);
            if (full) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float d = t - hl;
                const float g = std::exp(-(d * d) / (2.0f * 0.05f * 0.05f));
                if (g > 0.03f) dl->AddLine(pts[i], pts[i + 1], U32(hex(0xA8CCFF, 0.60f * g)), 3.0f);
            }
        }
    }

    // Еле заметная текстура: редкая точечная сетка, чтобы фон не выглядел плоским
    if (full) {
        const float step = 34.0f;
        const float ox = std::fmod(-px * 5.0f + 4000.0f * step, step);
        const float oy = std::fmod(-py * 5.0f + 4000.0f * step, step);
        const ImU32 dot = U32(hex(0x6F9BFF, 0.040f));
        for (float y = wp.y + oy; y < wp.y + wh; y += step) {
            for (float x = wp.x + ox; x < wp.x + ww; x += step) {
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 1.6f, y + 1.6f), dot);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Верхняя строка
// ---------------------------------------------------------------------------
void LibraryUI::drawTopBar(float ww, SDL_Window* window) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float barH = 44.0f;

    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + barH), U32(hex(0x060A15, 0.58f)));
    dl->AddLine(ImVec2(wp.x, wp.y + barH), ImVec2(wp.x + ww, wp.y + barH), U32(hex(kColBorder, 0.35f)), 1.0f);

    iconGamepad(dl, wp.x + 18.0f, wp.y + 11.0f, 24.0f, U32(hex(0x5A96FF)), U32(hex(kColBgDeep)));

    ImGui::SetCursorPos(ImVec2(50.0f, 10.0f));
    ImGui::PushFont(g_fontBold);
    ImGui::TextUnformatted("Библиотека игр");
    ImGui::PopFont();

    // Свои кнопки свернуть/развернуть/закрыть нужны только окну без системной рамки;
    // у обычного окна они дублировали бы системные.
    if (!window || !(SDL_GetWindowFlags(window) & SDL_WINDOW_BORDERLESS)) return;

    const float btnW = 38.0f;
    const float btnH = 28.0f;
    const float baseX = ww - btnW * 3.0f - 18.0f;
    const float baseY = 8.0f;

    auto drawWinBtn = [&](int idx, const char* idStr, int kind) {
        const float x = baseX + idx * btnW;
        ImGui::SetCursorPos(ImVec2(x, baseY));
        const bool clicked = ImGui::InvisibleButton(idStr, ImVec2(btnW, btnH));
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const ImVec2 p0(wp.x + x, wp.y + baseY);
        const ImVec2 p1(p0.x + btnW, p0.y + btnH);
        if (hov) {
            ImU32 hcol = (kind == 2) ? U32(hex(0xC93B3B, 0.85f)) : U32(hex(0x1E2D52, 0.75f));
            dl->AddRectFilled(p0, p1, hcol, 6.0f);
        }

        const float cx = p0.x + btnW * 0.5f;
        const float cy = p0.y + btnH * 0.5f;
        const ImU32 ic = hov ? U32(ImVec4(1, 1, 1, 1)) : U32(kMutedColor);
        if (kind == 0) {
            dl->AddLine(ImVec2(cx - 5.0f, cy + 2.0f), ImVec2(cx + 5.0f, cy + 2.0f), ic, 1.5f);
        }
        else if (kind == 1) {
            dl->AddRect(ImVec2(cx - 5.0f, cy - 5.0f), ImVec2(cx + 5.0f, cy + 5.0f), ic, 1.5f, 0, 1.4f);
        }
        else {
            dl->AddLine(ImVec2(cx - 4.5f, cy - 4.5f), ImVec2(cx + 4.5f, cy + 4.5f), ic, 1.5f);
            dl->AddLine(ImVec2(cx + 4.5f, cy - 4.5f), ImVec2(cx - 4.5f, cy + 4.5f), ic, 1.5f);
        }
        return clicked;
        };

    if (drawWinBtn(0, "##winMin", 0) && window) SDL_MinimizeWindow(window);
    if (drawWinBtn(1, "##winMax", 1) && window) {
        const Uint32 flags = SDL_GetWindowFlags(window);
        if (flags & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(window);
        else SDL_MaximizeWindow(window);
    }
    if (drawWinBtn(2, "##winClose", 2) && window) {
        SDL_Event ev{};
        ev.type = SDL_QUIT;
        SDL_PushEvent(&ev);
    }
}

// ---------------------------------------------------------------------------
// Заставка (~1,4 с): из чёрного проявляется фон, диагональные формы, логотип с бликом, "наезд камеры"
// ---------------------------------------------------------------------------
void LibraryUI::drawIntro(float t, float ww, float wh) {
    if (t >= 1.4f) return;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImVec2 o = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 o2(o.x + ww, o.y + wh);

    // Затемнение: почти чёрный экран -> из глубины проявляется фон -> раскрытие интерфейса
    float veil;
    if (t < 0.85f) veil = 0.995f;
    else            veil = 0.995f * (1.0f - easeInOutCubic(seg(t, 0.85f, 1.4f)));
    fg->AddRectFilled(o, o2, C32(hex(0x02040A, veil)));

    const float outFade = 1.0f - easeInOutCubic(seg(t, 0.9f, 1.4f));

    // Центральное голубое свечение
    {
        const float a = easeOutCubic(seg(t, 0.1f, 0.7f)) * outFade;
        const float R = std::min(ww, wh) * 0.55f;
        for (int i = 8; i >= 1; --i) {
            const float k = static_cast<float>(i) / 8.0f;
            fg->AddCircleFilled(ImVec2(o.x + ww * 0.5f, o.y + wh * 0.5f), R * k,
                C32(hex(0x2A6BFF, 0.050f * a * k)), 56);
        }
    }

    // Широкие полупрозрачные синие формы проходят по диагонали
    {
        const float a = easeOutCubic(seg(t, 0.05f, 0.6f)) * outFade;
        for (int i = 0; i < 3; ++i) {
            const float slide = (1.0f - easeOutExpo(seg(t, 0.07f * static_cast<float>(i), 0.75f + 0.07f * static_cast<float>(i)))) * ww * 0.55f;
            const float x0 = o.x + ww * (0.02f + 0.34f * static_cast<float>(i)) - slide;
            const float bw = ww * (0.20f + 0.05f * static_cast<float>(i));
            const float skew = wh * 0.50f;
            fg->AddQuadFilled(ImVec2(x0, o.y), ImVec2(x0 + bw, o.y),
                ImVec2(x0 + bw - skew, o2.y), ImVec2(x0 - skew, o2.y), C32(hex(0x2F6BFF, 0.10f * a)));
            fg->AddQuadFilled(ImVec2(x0 + bw * 0.25f, o.y), ImVec2(x0 + bw * 0.75f, o.y),
                ImVec2(x0 + bw * 0.75f - skew, o2.y), ImVec2(x0 + bw * 0.25f - skew, o2.y), C32(hex(0x5B97FF, 0.07f * a)));
        }
    }

    // Логотип: контроллер + Dendy / NES
    {
        const float aL = easeOutCubic(seg(t, 0.2f, 0.6f)) * (1.0f - seg(t, 0.95f, 1.35f));
        if (aL > 0.002f) {
            float s = 0.86f + 0.14f * easeOutExpo(seg(t, 0.15f, 0.7f));
            s *= 1.0f + 0.18f * easeInCubic(seg(t, 0.95f, 1.4f)); // "камера приближается"
            const float cx = o.x + ww * 0.5f;
            const float cy = o.y + wh * 0.5f;

            const float iconSz = 84.0f * s;
            const ImVec2 iconP(cx - iconSz * 0.5f, cy - 78.0f * s);
            ImFont* font = g_fontHero ? g_fontHero : ImGui::GetFont();
            const float fs = font->FontSize * s;
            const char* txt = "Dendy / NES";
            const ImVec2 tsz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, txt);
            const ImVec2 textP(cx - tsz.x * 0.5f, cy + 24.0f * s);

            iconGamepad(fg, iconP.x, iconP.y, iconSz, C32(hex(0x5A96FF, aL)), C32(hex(0x060A15, aL)));
            fg->AddText(font, fs, textP, C32(hex(0xF2F7FF, aL)), txt);

            // Световой блик: яркая полоса проходит по логотипу (перерисовываем его белым внутри полосы)
            const float p = seg(t, 0.55f, 0.9f);
            if (p > 0.0f && p < 1.0f) {
                const float bandX = lerpf(cx - 250.0f * s, cx + 250.0f * s, easeInOutCubic(p));
                const float pulse = std::sin(p * kPi);
                for (int k = 0; k < 3; ++k) {
                    const float hw = (7.0f + 11.0f * static_cast<float>(k)) * s;
                    const float a = (0.60f - 0.18f * static_cast<float>(k)) * pulse * aL;
                    fg->PushClipRect(ImVec2(bandX - hw, o.y), ImVec2(bandX + hw, o2.y), true);
                    iconGamepad(fg, iconP.x, iconP.y, iconSz, C32(ImVec4(1, 1, 1, a)), C32(hex(0x060A15, 0.0f)));
                    fg->AddText(font, fs, textP, C32(ImVec4(1, 1, 1, a)), txt);
                    fg->PopClipRect();
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Сцена запуска игры (~0,9 с): подсветка кнопки, обложка выходит на центр, остальное уходит в затемнение,
// синяя световая волна, крупное название. Реальная загрузка ROM не маскируется - см. финальный кадр.
// ---------------------------------------------------------------------------
void LibraryUI::drawLaunchScene(Library& lib, float tL, float ww, float wh) {
    if (launchIndex_ < 0 || static_cast<size_t>(launchIndex_) >= lib.size()) return;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImVec2 o = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 o2(o.x + ww, o.y + wh);
    GameEntry& g = lib.at(static_cast<size_t>(launchIndex_));
    SDL_Texture* tex = lib.coverTexture(static_cast<size_t>(launchIndex_));

    // Остальные карточки постепенно уходят в затемнение
    const float dim = easeOutCubic(seg(tL, 0.05f, 0.55f)) * 0.90f;
    fg->AddRectFilled(o, o2, C32(hex(0x03060F, dim)));

    // Кнопка запуска кратко подсвечивается
    {
        const float f = seg(tL, 0.0f, 0.18f);
        if (f < 1.0f) {
            const float a = std::sin(f * kPi) * 0.65f;
            fg->AddRectFilled(launchBtnP0_, launchBtnP0_ + launchBtnSize_, C32(ImVec4(1, 1, 1, a)), 12.0f);
            fg->AddRect(launchBtnP0_ - ImVec2(3, 3), launchBtnP0_ + launchBtnSize_ + ImVec2(3, 3),
                C32(hex(0x7FB2FF, a)), 14.0f, 0, 3.0f);
        }
    }

    // Обложка увеличивается и становится центральным элементом
    const float e = easeInOutCubic(seg(tL, 0.06f, 0.62f));
    const float aspect = launchCoverSize_.x / std::max(1.0f, launchCoverSize_.y);
    float th = std::min(wh * 0.50f, 400.0f);
    float tw = th * aspect;
    if (tw > ww * 0.42f) { tw = ww * 0.42f; th = tw / aspect; }
    const ImVec2 tp0(o.x + (ww - tw) * 0.5f, o.y + wh * 0.40f - th * 0.5f);
    const ImVec2 p0(lerpf(launchCoverP0_.x, tp0.x, e), lerpf(launchCoverP0_.y, tp0.y, e));
    const ImVec2 sz(lerpf(launchCoverSize_.x, tw, e), lerpf(launchCoverSize_.y, th, e));

    for (int k = 6; k >= 1; --k) {
        const float spread = static_cast<float>(k) * 5.0f;
        fg->AddRect(p0 - ImVec2(spread, spread), p0 + sz + ImVec2(spread, spread),
            C32(hex(0x3B82FF, 0.12f * e * (1.0f - static_cast<float>(k) / 7.0f))), 14.0f + spread, 0, 3.0f);
    }
    coverAt(fg, p0, sz.x, sz.y, tex, g.coverW, g.coverH, g.title, 1.0f, true);

    // Синяя световая волна проходит по экрану
    {
        const float wv = seg(tL, 0.28f, 0.80f);
        if (wv > 0.0f && wv < 1.0f) {
            const float cx = lerpf(o.x - 0.30f * ww, o2.x + 0.30f * ww, easeInOutCubic(wv));
            const float a = std::sin(wv * kPi);
            const ImU32 clear = C32(hex(0x3B82FF, 0.0f));
            for (int k = 0; k < 2; ++k) {
                const float hw = ww * (k == 0 ? 0.24f : 0.11f);
                const ImU32 core = C32(hex(k == 0 ? 0x2F6BFF : 0x9CC4FF, (k == 0 ? 0.30f : 0.45f) * a));
                fg->AddRectFilledMultiColor(ImVec2(cx - hw, o.y), ImVec2(cx, o2.y), clear, core, core, clear);
                fg->AddRectFilledMultiColor(ImVec2(cx, o.y), ImVec2(cx + hw, o2.y), core, clear, clear, core);
            }
        }
    }

    // Название игры появляется крупнее
    {
        const float ta = easeOutCubic(seg(tL, 0.40f, 0.80f));
        ImFont* font = g_fontHero ? g_fontHero : ImGui::GetFont();
        float fs = font->FontSize * 0.88f;
        ImVec2 tsz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, g.title.c_str());
        if (tsz.x > ww * 0.8f) {
            fs *= (ww * 0.8f) / tsz.x;
            tsz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, g.title.c_str());
        }
        const float ty = tp0.y + th + 28.0f + (1.0f - ta) * 14.0f;
        fg->AddText(font, fs, ImVec2(o.x + (ww - tsz.x) * 0.5f, ty), C32(ImVec4(0.96f, 0.98f, 1.0f, ta)), g.title.c_str());

        ImFont* sf = g_fontBold ? g_fontBold : ImGui::GetFont();
        const char* sub = "NES / Dendy";
        const ImVec2 ssz = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, sub);
        fg->AddText(sf, sf->FontSize, ImVec2(o.x + (ww - ssz.x) * 0.5f, ty + tsz.y + 8.0f),
            C32(hex(0x8EA3D2, ta * 0.9f)), sub);
    }

    // Финальный кадр: реальный статус загрузки (ROM грузит main сразу после этого кадра)
    if (tL >= 0.85f) {
        const float a = easeOutCubic(seg(tL, 0.85f, 0.95f));
        ImFont* sf = g_fontBold ? g_fontBold : ImGui::GetFont();
        const char* msg = "Загрузка игры...";
        const ImVec2 msz = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, msg);
        const float cx = o.x + ww * 0.5f;
        const float cy = o2.y - 58.0f;
        const float ang = static_cast<float>(ImGui::GetTime()) * 5.0f;
        const ImVec2 ctr(cx - msz.x * 0.5f - 22.0f, cy);
        fg->PathArcTo(ctr, 8.0f, ang, ang + 4.4f, 20);
        fg->PathStroke(C32(hex(0x7FB2FF, a)), 0, 2.6f);
        fg->AddText(sf, sf->FontSize, ImVec2(cx - msz.x * 0.5f, cy - msz.y * 0.5f), C32(hex(0xB8C7E8, a)), msg);
    }
}

// ---------------------------------------------------------------------------
// Главный экран библиотеки
// ---------------------------------------------------------------------------
int LibraryUI::draw(Library& lib, SDL_Window* window) {
    int launch = -1;
    ImGuiIO& io = ImGui::GetIO();
    const unsigned now = SDL_GetTicks();
    const float dt = std::min(0.05f, io.DeltaTime);
    auto A = [](float a) { return std::max(0.001f, a); };

    // ---------- временная шкала ----------
    bool resumed = false;
    if (!introStarted_) {
        introStarted_ = true;
        introStart_ = now;
        animStart_ = now;
        firstReveal_ = true;
    }
    else if (now - lastDrawTicks_ > 250) { // вернулись на экран (например, из игры)
        animStart_ = now;
        firstReveal_ = false;
        resumed = true;
    }
    lastDrawTicks_ = now;
    if (launchActive_ && launchReturned_) { // запуск не состоялся (ошибка) или мы вернулись из игры
        launchActive_ = false;
        launchReturned_ = false;
        animStart_ = now;
        firstReveal_ = false;
        resumed = true;
    }

    const float tIntro = firstReveal_ ? static_cast<float>(now - introStart_) / 1000.0f : 99.0f;
    // время появления интерфейса: после заставки - с момента её "раскрытия" (1,0 с)
    const float uiT = firstReveal_ ? (tIntro - 1.0f) : static_cast<float>(now - animStart_) / 1000.0f;
    const float cardBase = firstReveal_ ? 0.35f : 0.12f;
    const float tL = launchActive_ ? static_cast<float>(now - launchStart_) / 1000.0f : 0.0f;
    const bool blocked = launchActive_ || (firstReveal_ && tIntro < 1.15f);

    // ---------- геймпад: фронты нажатий крестовины/стика и Start/A, автоповтор при удержании ----------
    bool padFire[4] = { false, false, false, false }; // влево, вправо, вверх, вниз
    bool padStartFire = false;
    {
        static const uint8_t kDirMasks[4] = { Controller::Left, Controller::Right, Controller::Up, Controller::Down };
        const uint8_t ps = Controller::gamepadState();
        if (resumed) padPrev_ = ps; // вернулись из игры: удерживаемые кнопки не считаем нажатием
        const uint8_t startMask = static_cast<uint8_t>(Controller::Start | Controller::A);
        for (int k = 0; k < 4; ++k) {
            if (ps & kDirMasks[k]) {
                if (!(padPrev_ & kDirMasks[k])) {
                    padFire[k] = true;
                    padHold_[k] = 0.0f;
                    padRep_[k] = 0.0f;
                }
                else {
                    padHold_[k] += dt;
                    if (padHold_[k] > 0.38f) { // автоповтор: пауза 0,38 с, затем каждые 0,11 с
                        padRep_[k] += dt;
                        if (padRep_[k] >= 0.11f) { padRep_[k] -= 0.11f; padFire[k] = true; }
                    }
                }
            }
            else {
                padHold_[k] = 0.0f;
                padRep_[k] = 0.0f;
            }
        }
        padStartFire = (ps & startMask) && !(padPrev_ & startMask);
        padPrev_ = ps;

        // пока идёт заставка/запуск или открыт диалог - геймпад интерфейсом не управляет
        const bool anyPopup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        if (blocked || anyPopup) {
            for (int k = 0; k < 4; ++k) padFire[k] = false;
            padStartFire = false;
        }
        // движение мыши возвращает управление мыши (выбор геймпадом скрывается)
        if (std::fabs(io.MouseDelta.x) + std::fabs(io.MouseDelta.y) > 0.5f) padActive_ = false;
    }

    // ---------- адаптивное качество эффектов ----------
    avgDt_ += (dt - avgDt_) * 0.05f;
    if (!lowQuality_ && avgDt_ > 0.026f) lowQuality_ = true;       // < ~38 FPS - упрощаем фон
    else if (lowQuality_ && avgDt_ < 0.019f) lowQuality_ = false;
    fxFull_ = !lowQuality_;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::Begin("##launcher", nullptr, flags);
    ImGui::PopStyleVar(2);

    const float ww = ImGui::GetWindowWidth();
    const float wh = ImGui::GetWindowHeight();
    const float padX = 44.0f;
    const float contentW = std::max(240.0f, ww - padX * 2.0f);

    // ---------- параллакс фона (плавно следует за мышью) ----------
    {
        float tx = 0.0f, ty = 0.0f;
        if (fxFull_ && io.MousePos.x > -1.0e6f) {
            tx = std::max(-1.0f, std::min(1.0f, (io.MousePos.x - vp->WorkPos.x - ww * 0.5f) / (ww * 0.5f)));
            ty = std::max(-1.0f, std::min(1.0f, (io.MousePos.y - vp->WorkPos.y - wh * 0.5f) / (wh * 0.5f)));
        }
        const float k = std::min(1.0f, dt * 3.0f);
        parX_ += (tx - parX_) * k;
        parY_ += (ty - parY_) * k;
    }

    // ---------- фон (продолжает жить всегда) ----------
    {
        const float bgTime = static_cast<float>(std::fmod(static_cast<double>(now) / 1000.0, 3600.0));
        float zoom = 1.0f;
        if (firstReveal_) {
            zoom = 1.0f + 0.10f * easeOutCubic(seg(tIntro, 0.2f, 1.0f)) * (1.0f - easeOutCubic(seg(tIntro, 1.0f, 2.0f)));
        }
        if (launchActive_) zoom *= 1.0f + 0.04f * easeInOutCubic(seg(tL, 0.0f, 0.8f));
        drawBackground(ww, wh, bgTime, zoom);
    }

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(easeOutCubic(seg(uiT, 0.0f, 0.35f))));
    drawTopBar(ww, window);
    ImGui::PopStyleVar();

    const float topRowY = 74.0f;
    const float actionButtonSize = 48.0f;
    const float rowGap = 12.0f;
    const float searchW = std::max(120.0f, contentW - actionButtonSize * 2.0f - rowGap * 2.0f);
    const float ctrlH = 48.0f;
    const float pillR = ctrlH * 0.5f;

    ImGui::SetCursorPos(ImVec2(padX, topRowY));
    const ImVec2 searchPos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // ---------- поисковая панель: световая линия -> стеклянная поверхность ----------
    {
        const ImVec2 sp1(searchPos.x + searchW, searchPos.y + ctrlH);
        const bool hov = !blocked && ImGui::IsMouseHoveringRect(searchPos, sp1);
        searchHoverT_ = clamp01(searchHoverT_ + (hov ? 1.0f : -1.0f) * dt / 0.18f);
        searchFocusT_ = clamp01(searchFocusT_ + (searchActive_ ? 1.0f : -1.0f) * dt / 0.20f);
        const float hT = easeOutCubic(searchHoverT_);
        const float fT = easeOutCubic(searchFocusT_);

        // стеклянная поверхность вырастает из линии
        const float bodyA = easeOutCubic(seg(uiT, 0.30f, 0.60f));
        const float bodyH = ctrlH * easeOutExpo(seg(uiT, 0.30f, 0.68f));
        if (bodyH > 1.0f) {
            const float y0 = searchPos.y + (ctrlH - bodyH) * 0.5f;
            const ImVec2 b0(searchPos.x, y0), b1(sp1.x, y0 + bodyH);
            const float rr = std::min(pillR, bodyH * 0.5f);
            ImVec4 fillC = mix(hex(0x0C1326, 0.90f), hex(0x101A33, 0.92f), hT);
            fillC.w *= bodyA;
            ImVec4 borderC = mix(mix(hex(kColBorder, 0.80f), hex(0x4569B5, 0.80f), hT), hex(0x6AA2FF, 0.95f), fT);
            borderC.w *= bodyA;
            // подсветка контура при фокусе
            for (int k = 3; k >= 1; --k) {
                const float sp = static_cast<float>(k) * 2.0f;
                dl->AddRect(ImVec2(b0.x - sp, b0.y - sp), ImVec2(b1.x + sp, b1.y + sp),
                    U32(hex(0x4A8DFF, 0.20f * fT * (1.0f - static_cast<float>(k - 1) / 3.0f))), rr + sp, 0, 2.0f);
            }
            dl->AddRectFilled(b0, b1, U32(fillC), rr);
            dl->AddRect(b0, b1, U32(borderC), rr, 0, 1.0f);
        }

        // тонкая световая линия проходит слева направо
        const float lp = seg(uiT, 0.05f, 0.48f);
        const float la = 1.0f - seg(uiT, 0.42f, 0.70f);
        if (lp > 0.0f && la > 0.01f) {
            const float cyL = searchPos.y + ctrlH * 0.5f;
            const float xs = searchPos.x + pillR;
            const float xe = xs + (searchW - 2.0f * pillR) * easeInOutCubic(lp);
            dl->AddLine(ImVec2(xs, cyL), ImVec2(xe, cyL), U32(hex(0x4A8DFF, 0.18f * la)), 7.0f);
            dl->AddLine(ImVec2(xs, cyL), ImVec2(xe, cyL), U32(hex(0xBBD6FF, 0.95f * la)), 2.0f);
            dl->AddCircleFilled(ImVec2(xe, cyL), 9.0f, U32(hex(0x5B97FF, 0.20f * la)));
            dl->AddCircleFilled(ImVec2(xe, cyL), 4.0f, U32(hex(0xFFFFFF, 0.95f * la)));
        }

        // иконка поиска появляется с небольшим масштабированием
        const float iconS = 0.55f + 0.45f * easeOutExpo(seg(uiT, 0.45f, 0.80f));
        const float iconA = easeOutCubic(seg(uiT, 0.45f, 0.75f));
        ImVec4 ic = mix(kMutedColor, ImVec4(0.80f, 0.88f, 1.0f, 1.0f), fT);
        ic.w *= iconA;
        iconSearch(dl, searchPos.x + 30.0f, searchPos.y + 24.0f, 20.0f, iconS, U32(ic));
    }

    ImGui::SetCursorPos(ImVec2(padX + 50.0f, topRowY + (ctrlH - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(seg(uiT, 0.55f, 0.90f))); // placeholder проявляется плавно
    ImGui::PushItemWidth(searchW - 68.0f);
    ImGui::InputTextWithHint("##search", "Поиск по играм...", searchBuf_, sizeof(searchBuf_));
    searchActive_ = ImGui::IsItemActive();
    ImGui::PopItemWidth();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);

    // ---------- две круглые кнопки справа от поиска ----------
    {
        const float slide = (1.0f - easeOutExpo(seg(uiT, 0.35f, 0.85f))) * 42.0f;
        const float buttonAlpha = easeOutCubic(seg(uiT, 0.35f, 0.75f));
        const float settingsX = padX + searchW + rowGap + slide;
        const float addX = settingsX + actionButtonSize + rowGap;

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(buttonAlpha));

        ImGui::SetCursorPos(ImVec2(settingsX, topRowY));
        const ImVec2 settingsPos = ImGui::GetCursorScreenPos();
        const bool settingsPressed = ImGui::InvisibleButton("##openSettings", ImVec2(actionButtonSize, actionButtonSize));
        const bool settingsHovered = ImGui::IsItemHovered();
        if (settingsHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (settingsPressed && !blocked) settingsOpen_ = true;
        const ImVec2 settingsCenter(settingsPos.x + actionButtonSize * 0.5f,
                                    settingsPos.y + actionButtonSize * 0.5f);
        const ImU32 settingsFill = U32(settingsHovered ? hex(0x1B3157, 0.98f) : hex(0x111E36, 0.96f));
        const ImU32 settingsBorder = U32(settingsHovered ? hex(0x659BEE, 0.95f) : hex(0x304A78, 0.88f));
        dl->AddCircleFilled(settingsCenter, actionButtonSize * 0.5f - 1.0f, settingsFill, 48);
        dl->AddCircle(settingsCenter, actionButtonSize * 0.5f - 1.0f, settingsBorder, 48, 1.2f);

        // Тонкая шестерёнка: гладкий контур, короткие зубцы и аккуратная внутренняя втулка.
        const ImU32 gearColor = U32(settingsHovered ? hex(0xFFFFFF) : hex(0xC9D9F5));
        for (int tooth = 0; tooth < 8; ++tooth) {
            const float angle = static_cast<float>(tooth) * (kPi / 4.0f);
            const ImVec2 inner(settingsCenter.x + std::cos(angle) * 8.0f,
                               settingsCenter.y + std::sin(angle) * 8.0f);
            const ImVec2 outer(settingsCenter.x + std::cos(angle) * 10.0f,
                               settingsCenter.y + std::sin(angle) * 10.0f);
            dl->AddLine(inner, outer, gearColor, 1.55f);
        }
        dl->AddCircle(settingsCenter, 7.8f, gearColor, 40, 1.55f);
        dl->AddCircle(settingsCenter, 3.0f, gearColor, 32, 1.45f);

        ImGui::SetCursorPos(ImVec2(addX, topRowY));
        const ImVec2 addPos = ImGui::GetCursorScreenPos();
        const bool addPressed = ImGui::InvisibleButton("##importGame", ImVec2(actionButtonSize, actionButtonSize));
        const bool addHovered = ImGui::IsItemHovered();
        if (addHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (addPressed && !blocked) handleAddGame(lib, window);
        const ImVec2 addCenter(addPos.x + actionButtonSize * 0.5f,
                               addPos.y + actionButtonSize * 0.5f);
        const ImU32 addFill = U32(addHovered ? hex(0x438AFF, 1.0f) : hex(0x2872F5, 1.0f));
        const ImU32 addBorder = U32(addHovered ? hex(0x91B9FF, 1.0f) : hex(0x5792FF, 0.95f));
        dl->AddCircleFilled(addCenter, actionButtonSize * 0.5f - 1.0f, addFill, 48);
        dl->AddCircle(addCenter, actionButtonSize * 0.5f - 1.0f, addBorder, 48, 1.2f);
        const ImU32 plusColor = U32(hex(0xFFFFFF, 0.98f));
        dl->AddLine(ImVec2(addCenter.x - 7.0f, addCenter.y),
                    ImVec2(addCenter.x + 7.0f, addCenter.y), plusColor, 2.0f);
        dl->AddLine(ImVec2(addCenter.x, addCenter.y - 7.0f),
                    ImVec2(addCenter.x, addCenter.y + 7.0f), plusColor, 2.0f);

        ImGui::PopStyleVar();
    }

    const std::string query = utf8Lower(searchBuf_);

    std::vector<size_t> ids;
    ids.reserve(lib.size());
    for (size_t i = 0; i < lib.size(); ++i) {
        if (query.empty() || utf8Lower(lib.at(i).title).find(query) != std::string::npos) {
            ids.push_back(i);
        }
    }

    const float gridTopY = topRowY + ctrlH + 26.0f;
    const float statusH = 34.0f;
    const float gridH = std::max(140.0f, wh - gridTopY - statusH - 18.0f);

    ImGui::SetCursorPos(ImVec2(padX, gridTopY));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::BeginChild("##libraryContent", ImVec2(contentW, gridH), ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (ids.empty()) {
        const float a = easeOutCubic(seg(uiT, 0.5f, 0.9f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(a));
        ImGui::Dummy(ImVec2(0, 64.0f));
        ImGui::PushFont(g_fontBold);
        ImGui::TextUnformatted(lib.size() == 0
            ? "Библиотека пока пуста" : "Ничего не найдено");
        ImGui::PopFont();
        ImGui::TextDisabled("%s", lib.size() == 0
            ? "Нажми «Загрузить игру», чтобы добавить ROM-файл .nes."
            : "Измени поисковый запрос, чтобы увидеть игры.");
        ImGui::PopStyleVar();
    }
    else {
        // ---------- большой баннер выбранной игры ----------
        // Если пользователь ещё ничего не выбирал, показываем первую игру из текущей выдачи.
        int featuredIndex = selectedIndex_;
        bool featuredVisible = false;
        for (size_t id : ids) {
            if (static_cast<int>(id) == featuredIndex) { featuredVisible = true; break; }
        }
        if (!featuredVisible) featuredIndex = static_cast<int>(ids.front());

        GameEntry& featured = lib.at(static_cast<size_t>(featuredIndex));
        const float bannerX = 12.0f;
        const float bannerY = 14.0f;
        const float bannerW = contentW - 24.0f;
        const float bannerH = std::max(188.0f, std::min(226.0f, gridH * 0.30f));
        const ImVec2 bannerP0 = ImGui::GetWindowPos() + ImVec2(bannerX, bannerY);
        const ImVec2 bannerP1 = bannerP0 + ImVec2(bannerW, bannerH);
        ImDrawList* bannerDl = ImGui::GetWindowDrawList();

        // Поверхность использует ту же палитру, скругления и мягкий контур лаунчера.
        bannerDl->AddRectFilled(bannerP0 + ImVec2(0.0f, 7.0f), bannerP1 + ImVec2(0.0f, 7.0f),
            U32(hex(0x000000, 0.20f)), 20.0f);
        bannerDl->AddRectFilled(bannerP0, bannerP1, U32(hex(0x12203B, 0.97f)), 20.0f);
        bannerDl->AddRect(bannerP0, bannerP1, U32(hex(kColBorder, 0.92f)), 20.0f, 0, 1.2f);
        // Небольшое фоновое свечение справа — в существующих синих оттенках.
        for (int k = 5; k >= 1; --k) {
            const float r = static_cast<float>(k) / 5.0f;
            bannerDl->AddCircleFilled(ImVec2(bannerP1.x - bannerW * 0.08f, bannerP0.y + bannerH * 0.50f),
                bannerH * (0.42f + 0.10f * r), U32(hex(0x3478E8, 0.025f * r)), 48);
        }

        const float featureCoverW = std::min(154.0f, bannerH - 34.0f);
        const float featureCoverH = bannerH - 32.0f;
        const ImVec2 featureCoverPos(bannerP0.x + 18.0f, bannerP0.y + 16.0f);
        coverAt(bannerDl, featureCoverPos, featureCoverW, featureCoverH,
            lib.coverTexture(static_cast<size_t>(featuredIndex)), featured.coverW, featured.coverH,
            featured.title, 1.0f, false);

        const float textX = featureCoverPos.x + featureCoverW + 26.0f;
        const float textW = std::max(120.0f, bannerW - (textX - bannerP0.x) - 28.0f);
        ImFont* eyebrowFont = g_fontBold ? g_fontBold : ImGui::GetFont();
        const char* eyebrow = "РЕКОМЕНДУЕМ ВАМ";
        bannerDl->AddText(eyebrowFont, eyebrowFont->FontSize * 0.78f,
            ImVec2(textX, bannerP0.y + 25.0f), U32(hex(0x8FB5F5)), eyebrow);

        ImFont* featureFont = g_fontHero ? g_fontHero : (g_fontTitle ? g_fontTitle : ImGui::GetFont());
        float featureFs = std::min(featureFont->FontSize * 0.72f, 34.0f);
        const std::string featureTitle = ellipsize(featured.title, textW);
        ImVec2 featureTitleSize = featureFont->CalcTextSizeA(featureFs, FLT_MAX, textW, featureTitle.c_str());
        bannerDl->AddText(featureFont, featureFs,
            ImVec2(textX, bannerP0.y + 55.0f), U32(hex(0xF3F7FF)), featureTitle.c_str());

        const char* featureSub = featured.romMissing ? "ROM-файл не найден" : "NES / Dendy  •  Готова к запуску";
        bannerDl->AddText(eyebrowFont, eyebrowFont->FontSize * 0.88f,
            ImVec2(textX, bannerP0.y + 55.0f + featureTitleSize.y + 9.0f),
            U32(featured.romMissing ? hex(0xFF8F89) : hex(0xA2B2D0)), featureSub);

        const float featureBtnW = std::min(206.0f, textW);
        const float featureBtnH = 42.0f;
        const ImVec2 featureBtnPos(textX, bannerP1.y - featureBtnH - 20.0f);
        ImGui::SetCursorScreenPos(featureBtnPos);
        ImGui::BeginDisabled(featured.romMissing);
        const bool featurePressed = styledButton("Запустить игру##featuredLaunch", featureBtnW,
            featureBtnH, BtnKind::Primary, 11.0f, true);
        ImGui::EndDisabled();
        if (featurePressed && !blocked && !launchActive_) {
            launchActive_ = true;
            launchReturned_ = false;
            launchStart_ = now;
            startLaunchSound();
            launchIndex_ = featuredIndex;
            launchCoverP0_ = featureCoverPos;
            launchCoverSize_ = ImVec2(featureCoverW, featureCoverH);
            launchBtnP0_ = featureBtnPos;
            launchBtnSize_ = ImVec2(featureBtnW, featureBtnH);
        }
        if (featured.romMissing) {
            // Disabled-кнопка остаётся в том же месте; подсказка сообщает причину.
            ImGui::SetCursorScreenPos(ImVec2(featureBtnPos.x + featureBtnW + 14.0f, featureBtnPos.y + 12.0f));
            ImGui::TextDisabled("Файл недоступен");
        }

        const float gap = 24.0f;
        const float gridPadX = 12.0f;   // запас по краям под свечение и подъём карточек
        const float gridPadTop = bannerH + 34.0f;
        // Карточки располагаются в один горизонтальный ряд; остальные доступны прокруткой.
        const float cardW = std::max(280.0f, std::min(360.0f, contentW * 0.31f));
        const int   cols = std::max(1, static_cast<int>(ids.size()));
        const float cardPadX = 20.0f;
        const float cardPadTop = 18.0f;
        const float bottomPad = 18.0f;
        const float extraHeightY = 18.0f;
        const float coverW = std::max(80.0f, cardW - cardPadX * 2.0f);
        const float coverAspectY = 0.70f;
        const float coverH = std::max(140.0f, coverW * coverAspectY);
        const float gapAfterCov = 16.0f;
        const float titleLineH = 26.0f;
        const float subLineH = 22.0f;
        const float gapBeforeBtn = 20.0f;
        const float btnH = 48.0f;
        const float cardH = cardPadTop + coverH + gapAfterCov + titleLineH + subLineH +
            gapBeforeBtn + btnH + bottomPad + extraHeightY;

        ImGuiStorage* gridStore = ImGui::GetStateStorage();
        const bool gridHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        ImDrawList* gdl = ImGui::GetWindowDrawList();

        // ---------- выбор игры геймпадом ----------
        bool padLaunch = false;
        {
            const int N = static_cast<int>(ids.size());
            int selPos = -1;
            for (int n = 0; n < N; ++n) if (static_cast<int>(ids[static_cast<size_t>(n)]) == selectedIndex_) { selPos = n; break; }

            const bool anyDir = padFire[0] || padFire[1] || padFire[2] || padFire[3];
            if (anyDir || padStartFire) {
                const bool wasActive = padActive_;
                padActive_ = true;
                if (selPos < 0) selPos = 0;
                if (wasActive) {
                    int ns = selPos;
                    if (padFire[0]) ns = std::max(0, selPos - 1);
                    if (padFire[1]) ns = std::min(N - 1, selPos + 1);
                    // В горизонтальной ленте выбор перемещается только влево/вправо.
                    selPos = ns;
                }
                // первое нажатие направления только показывает выбор; Start/A запускает сразу
                if (padStartFire) padLaunch = true;
                const int previousSelection = selectedIndex_;
                selectedIndex_ = static_cast<int>(ids[static_cast<size_t>(selPos)]);
                if (anyDir && selectedIndex_ != previousSelection) playNavigationSound();

                // Автопрокрутка по горизонтали выполняется ниже для выбранной карточки.
            }
            else if (selPos < 0 && padActive_) {
                // выбранная игра исчезла из выдачи (поиск/удаление) - выбираем первую видимую
                selectedIndex_ = static_cast<int>(ids[0]);
            }

            if (scrollTargetValid_) {
                if (io.MouseWheel != 0.0f) {
                    scrollTargetValid_ = false; // колесо мыши отменяет автопрокрутку
                }
                else {
                    const float cur = ImGui::GetScrollY();
                    const float k = std::min(1.0f, dt * 12.0f);
                    float nxt = cur + (scrollTarget_ - cur) * k;
                    if (std::fabs(scrollTarget_ - cur) < 0.6f) { nxt = scrollTarget_; scrollTargetValid_ = false; }
                    ImGui::SetScrollY(nxt);
                }
            }
        }
        const float selPulse = 0.5f + 0.5f * std::sin(static_cast<float>(now) / 1000.0f * 3.2f);

        for (size_t n = 0; n < ids.size(); ++n) {
            const size_t i = ids[n];
            const int col = static_cast<int>(n);
            const int row = 0;
            GameEntry& g = lib.at(i);

            // Карточки появляются по очереди: 0,35 / 0,48 / 0,61 с ...
            const float delay = cardBase + 0.13f * static_cast<float>(std::min<size_t>(n, 8)) +
                0.04f * static_cast<float>(n > 8 ? n - 8 : 0);
            const float u = (uiT - delay) / 0.65f;
            if (u <= 0.0f) continue;

            const float pulse = std::sin(clamp01(u / 0.6f) * kPi);                      // 1. мягкое свечение
            const float aOutline = easeOutCubic(seg(u, 0.05f, 0.40f));                  // 2. контур
            const float aFill = easeOutCubic(seg(u, 0.20f, 0.65f));                     // 3. раскрытие карточки
            const float dy = (1.0f - easeOutExpo(seg(u, 0.10f, 0.80f))) * 18.0f;
            const float aCover = easeOutCubic(seg(u, 0.35f, 0.75f));                    // 4. обложка отдельно
            const float aTitle = easeOutCubic(seg(u, 0.50f, 0.85f));                    // 5. название
            const float aSub = easeOutCubic(seg(u, 0.60f, 0.92f));                      // 6. NES / Dendy
            const float aBtn = seg(u, 0.65f, 1.00f);                                    // 7. кнопка из света

            const bool launching = launchActive_ && static_cast<int>(i) == launchIndex_;
            const float aLaunch = launching ? 1.0f - easeOutCubic(seg(tL, 0.0f, 0.35f)) : 1.0f;

            ImGui::PushID(static_cast<int>(i));
            ImGui::SetCursorPos(ImVec2(gridPadX + static_cast<float>(col) * (cardW + gap),
                gridPadTop));
            const ImVec2 cPos = ImGui::GetCursorScreenPos();

            // hover: плавное приближение (3-4 px) + свечение
            const ImGuiID hid = ImGui::GetID("##hover");
            const bool rectHov = ImGui::IsMouseHoveringRect(cPos, ImVec2(cPos.x + cardW, cPos.y + cardH));
            // При управлении мышью баннер следует за карточкой, на которую наведён курсор.
            if (rectHov && gridHovered && !blocked && !padActive_ && selectedIndex_ != static_cast<int>(i)) {
                selectedIndex_ = static_cast<int>(i);
                playNavigationSound();
            }
            const bool padSel = padActive_ && static_cast<int>(i) == selectedIndex_;
            const bool hoverNow = !blocked && ((rectHov && gridHovered) || menuCard_ == static_cast<int>(i) || padSel);
            const float e = easeOutCubic(stepState(gridStore, hid, hoverNow, 0.20f));
            const float lift = 4.0f * e;
            const float grow = 3.0f * e;

            const ImVec2 rp0(cPos.x - grow, cPos.y - grow - lift + dy);
            const ImVec2 rp1(cPos.x + cardW + grow, cPos.y + cardH + grow - lift + dy);

            // мягкая тень и динамическое освещение вокруг активной карточки
            if (e > 0.01f) {
                const int layers = fxFull_ ? 4 : 2;
                for (int k = 0; k < layers; ++k) {
                    const float inf = 4.0f + static_cast<float>(k) * 5.0f;
                    gdl->AddRectFilled(ImVec2(rp0.x - inf, rp0.y - inf + 9.0f), ImVec2(rp1.x + inf, rp1.y + inf + 9.0f),
                        U32(hex(0x000000, 0.10f * e * aLaunch * (1.0f - static_cast<float>(k) / layers))), 22.0f + inf);
                }
            }
            {
                const float glowA = 0.24f * e + 0.55f * pulse + (padSel ? 0.22f + 0.12f * selPulse : 0.0f);
                if (glowA > 0.01f) {
                    const int layers = fxFull_ ? 6 : 3;
                    for (int k = 0; k < layers; ++k) {
                        const float inf = 2.0f + static_cast<float>(k) * 3.0f;
                        gdl->AddRect(ImVec2(rp0.x - inf, rp0.y - inf), ImVec2(rp1.x + inf, rp1.y + inf),
                            U32(hex(0x3B82FF, glowA * 0.45f * aLaunch * (1.0f - static_cast<float>(k) / layers))),
                            22.0f + inf, 0, 3.0f);
                    }
                }
            }

            ImGui::SetCursorScreenPos(rp0);
            ImVec4 bg = mix(hex(kColCard), hex(kColCardHover), e);
            bg.w = 0.88f * aFill * aLaunch;
            ImVec4 br = mix(hex(kColBorder), hex(0x5B86E0), e);
            if (padSel) br = mix(br, hex(0xA9CBFF), 0.55f + 0.25f * selPulse);
            br.w = 0.82f * aOutline * aLaunch;
            ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
            ImGui::PushStyleColor(ImGuiCol_Border, br);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 22.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(cardPadX + grow, cardPadTop + grow));

            ImGui::BeginChild("##gameCard", ImVec2(cardW + 2.0f * grow, cardH + 2.0f * grow), ImGuiChildFlags_Borders,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);

            ImDrawList* cdl = ImGui::GetWindowDrawList();
            const ImVec2 covPos = ImGui::GetCursorScreenPos();

            // --- обложка + кнопка меню (три точки) ---
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(aCover * aLaunch));
            SDL_Texture* tex = lib.coverTexture(i);
            coverAt(cdl, covPos, coverW, coverH, tex, g.coverW, g.coverH, g.title, 1.0f + 0.06f * e, false);
            ImGui::Dummy(ImVec2(coverW, coverH));

            if (padSel) { // подсказка: этой игрой управляет геймпад
                const char* badge = "START";
                ImFont* bf = g_fontBold ? g_fontBold : ImGui::GetFont();
                const float bfs = bf->FontSize * 0.78f;
                const ImVec2 bts = bf->CalcTextSizeA(bfs, FLT_MAX, 0.0f, badge);
                const ImVec2 b0(covPos.x + 10.0f, covPos.y + 10.0f);
                const ImVec2 b1(b0.x + bts.x + 20.0f, b0.y + bts.y + 10.0f);
                cdl->AddRectFilled(b0, b1, U32(hex(kColAccent, 0.92f)), 10.0f);
                cdl->AddRect(b0, b1, U32(hex(0xA9CBFF, 0.8f)), 10.0f, 0, 1.0f);
                cdl->AddText(bf, bfs, ImVec2(b0.x + 10.0f, b0.y + 5.0f), U32(ImVec4(1, 1, 1, 1)), badge);
            }

            const float menuBtnSize = 32.0f;
            const float menuBtnX = covPos.x + coverW - menuBtnSize - 10.0f;
            const float menuBtnY = covPos.y + 10.0f;
            ImGui::SetCursorScreenPos(ImVec2(menuBtnX, menuBtnY));
            const bool menuClicked = ImGui::InvisibleButton("##dotsBtn", ImVec2(menuBtnSize, menuBtnSize));
            const bool menuHov = ImGui::IsItemHovered();
            if (menuHov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

            const bool menuOpenHere = (menuCard_ == static_cast<int>(i));
            const float dotsT = easeOutCubic(stepState(ImGui::GetStateStorage(), ImGui::GetID("##dotsAnim"),
                menuHov || menuOpenHere, 0.20f));
            cdl->AddRectFilled(ImVec2(menuBtnX, menuBtnY), ImVec2(menuBtnX + menuBtnSize, menuBtnY + menuBtnSize),
                U32(mix(hex(0x0C1222, 0.72f), hex(0x1E2D52, 0.92f), dotsT)), 9.0f);
            iconDots(cdl, menuBtnX + menuBtnSize * 0.5f, menuBtnY + menuBtnSize * 0.5f, dotsT * (kPi * 0.5f),
                U32(mix(ImVec4(0.90f, 0.94f, 1.0f, 0.92f), ImVec4(1, 1, 1, 1), dotsT)));
            ImGui::PopStyleVar();

            if (menuClicked && !blocked) {
                ImGui::OpenPopup("##cardActions");
                menuCard_ = static_cast<int>(i);
                menuStart_ = now;
            }

            // --- контекстное меню: появляется от кнопки с плавным масштабом/сдвигом ---
            if (ImGui::IsPopupOpen("##cardActions")) {
                const float pa = easeOutExpo(seg(static_cast<float>(now - menuStart_) / 1000.0f, 0.0f, 0.22f));
                ImGui::SetNextWindowPos(ImVec2(menuBtnX + menuBtnSize, menuBtnY + menuBtnSize + 6.0f - (1.0f - pa) * 10.0f),
                    ImGuiCond_Always, ImVec2(1.0f, 0.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(pa));
                if (ImGui::BeginPopup("##cardActions")) {
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));
                    if (ImGui::MenuItem("Сменить обложку")) {
                        std::string f = platform::openFileDialog(window, platform::FileKind::Image);
                        if (!f.empty()) {
                            lib.setCover(i, f);
                            if (!lib.save()) setStatus(lib.lastError(), true);
                        }
                    }
                    if (ImGui::MenuItem("Переименовать")) {
                        renameIndex_ = static_cast<int>(i);
                        std::snprintf(renameBuf_, sizeof(renameBuf_), "%s", g.title.c_str());
                        openRename_ = true;
                        focusRename_ = true;
                    }
                    ImGui::PushStyleColor(ImGuiCol_Text, hex(kColDanger));
                    if (ImGui::MenuItem("Удалить")) {
                        deleteIndex_ = static_cast<int>(i);
                        openDelete_ = true;
                    }
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar();
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();
            }
            else if (menuCard_ == static_cast<int>(i)) {
                menuCard_ = -1;
            }

            // --- название и подпись появляются с небольшой задержкой ---
            ImGui::SetCursorScreenPos(ImVec2(covPos.x, covPos.y + coverH + gapAfterCov + (1.0f - aTitle) * 6.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(aTitle * aLaunch));
            ImGui::PushFont(g_fontTitle);
            const std::string shownTitle = ellipsize(g.title, coverW);
            ImGui::TextUnformatted(shownTitle.c_str());
            ImGui::PopFont();
            if (ImGui::IsItemHovered() && shownTitle != g.title) ImGui::SetTooltip("%s", g.title.c_str());
            ImGui::PopStyleVar();

            ImGui::SetCursorScreenPos(ImVec2(covPos.x, covPos.y + coverH + gapAfterCov + titleLineH + 2.0f + (1.0f - aSub) * 6.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(aSub * aLaunch));
            if (g.romMissing) ImGui::TextColored(hex(0xFF8F89), "ROM-файл не найден");
            else              ImGui::TextDisabled("NES / Dendy");
            ImGui::PopStyleVar();

            // --- кнопка запуска формируется из светового градиента ---
            const float btnY = covPos.y + coverH + gapAfterCov + titleLineH + subLineH +
                gapBeforeBtn + (extraHeightY * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(covPos.x, btnY));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(aBtn * aLaunch));
            ImGui::BeginDisabled(g.romMissing);
            bool pressed = styledButton("Запустить##launch", coverW, btnH, BtnKind::Primary, 12.0f, true,
                easeOutExpo(aBtn));
            ImGui::EndDisabled();
            ImGui::PopStyleVar();
            if (padSel && padLaunch) {
                if (g.romMissing) setStatus("ROM-файл не найден: " + g.title, true);
                else pressed = true;
            }

            if (pressed && !blocked && !launchActive_) {
                launchActive_ = true;
                launchReturned_ = false;
                launchStart_ = now;
                startLaunchSound();
                launchIndex_ = static_cast<int>(i);
                launchCoverP0_ = covPos;
                launchCoverSize_ = ImVec2(coverW, coverH);
                launchBtnP0_ = ImVec2(covPos.x, btnY);
                launchBtnSize_ = ImVec2(coverW, btnH);
            }

            ImGui::EndChild();
            ImGui::PopID();
        }

        const float totalCardsW = gridPadX * 2.0f + static_cast<float>(ids.size()) * cardW +
            static_cast<float>(ids.size() > 0 ? ids.size() - 1 : 0) * gap;
        ImGui::SetCursorPos(ImVec2(totalCardsW, gridPadTop + cardH + 24.0f));
        ImGui::Dummy(ImVec2(1.0f, 1.0f));

        // При управлении геймпадом прокручиваем ленту к выбранной карточке.
        if (padActive_ && selectedIndex_ >= 0) {
            int selectedPos = -1;
            for (size_t n = 0; n < ids.size(); ++n)
                if (static_cast<int>(ids[n]) == selectedIndex_) { selectedPos = static_cast<int>(n); break; }
            if (selectedPos >= 0) {
                const float left = gridPadX + static_cast<float>(selectedPos) * (cardW + gap);
                const float right = left + cardW + 12.0f;
                const float sx = ImGui::GetScrollX();
                if (left < sx) ImGui::SetScrollX(left);
                else if (right > sx + contentW) ImGui::SetScrollX(right - contentW);
            }
        }
    }

    ImGui::EndChild();

    // ---------- строка статуса: уведомления появляются и уходят плавно ----------
    {
        const float aSt = easeOutCubic(seg(uiT, 0.8f, 1.2f));
        const ImVec2 wp0 = ImGui::GetWindowPos();
        const float stY = wh - statusH - 8.0f;
        const bool active = !status_.empty() && now < statusUntil_;
        const float sAge = active ? static_cast<float>(now - statusStart_) / 1000.0f : 99.0f;
        const float sIn = active ? easeOutCubic(seg(sAge, 0.0f, 0.35f)) : 1.0f;
        const float sOut = active ? clamp01(static_cast<float>(statusUntil_ - now) / 400.0f) : 1.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, A(aSt));
        const ImVec2 s0(wp0.x + padX, wp0.y + stY);
        const ImVec2 s1(wp0.x + ww - padX, wp0.y + stY + statusH);
        dl->AddRectFilled(s0, s1, U32(hex(0x0D1529, 0.85f)), 11.0f);
        if (active) {
            const float tint = 0.16f * (1.0f - seg(sAge, 0.0f, 0.9f)) * sOut;
            dl->AddRectFilled(s0, s1, U32(hex(statusIsError_ ? 0xE5534B : 0x35D39A, tint)), 11.0f);
        }
        const float dotR = 4.0f + (active ? 2.0f * std::sin(seg(sAge, 0.0f, 0.6f) * kPi) : 0.0f);
        dl->AddCircleFilled(ImVec2(wp0.x + padX + 15.0f, wp0.y + stY + statusH * 0.5f),
            dotR, U32(hex(statusIsError_ && active ? 0xE5534B : 0x35D39A)));

        const char* statusText = active ? status_.c_str() : "Готов к запуску";
        const float txA = active ? sIn * sOut : 1.0f;
        dl->AddText(
            ImVec2(wp0.x + padX + 27.0f + (1.0f - sIn) * 14.0f,
                wp0.y + stY + (statusH - ImGui::GetTextLineHeight()) * 0.5f),
            U32(hex(0xB8C7E8, txA)), statusText);

        if (padActive_ && ww > 900.0f) {
            const char* hint = "Крестовина / стик - выбор     Start или A - запустить";
            const ImVec2 hs = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(wp0.x + (ww - hs.x) * 0.5f, wp0.y + stY + (statusH - hs.y) * 0.5f),
                U32(hex(0x9CC4FF, 0.85f)), hint);
        }

        char countBuf[64];
        std::snprintf(countBuf, sizeof(countBuf), "%d игр  |  Dendy / NES", static_cast<int>(lib.size()));
        const ImVec2 countSz = ImGui::CalcTextSize(countBuf);
        dl->AddText(
            ImVec2(wp0.x + ww - padX - countSz.x - 15.0f,
                wp0.y + stY + (statusH - countSz.y) * 0.5f),
            U32(hex(0x8EA3D2)), countBuf);
        ImGui::PopStyleVar();
    }

    ImGui::End();
    drawSettings();
    drawPopups(lib);

    // ---------- слои переднего плана: заставка и сцена запуска ----------
    if (firstReveal_) drawIntro(tIntro, ww, wh);
    if (launchActive_) {
        drawLaunchScene(lib, tL, ww, wh);
        if (!launchReturned_ && tL >= 0.9f && !isLaunchSoundPlaying()) {
            launchReturned_ = true;
            launch = launchIndex_; // main загрузит ROM только после окончания звука и анимации
        }
    }
    return launch;
}

// ---------------------------------------------------------------------------
// Настройки управления: отдельные секции клавиатуры и геймпада.
// ---------------------------------------------------------------------------
void LibraryUI::drawSettings() {
    if (!settingsOpen_) return;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float windowWidth = std::min(900.0f, std::max(640.0f, viewport->WorkSize.x - 48.0f));
    const float windowHeight = std::min(700.0f, std::max(480.0f, viewport->WorkSize.y - 48.0f));
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
        viewport->WorkPos.y + viewport->WorkSize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(windowWidth, windowHeight), ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(0.94f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 17.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f, 5.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, hex(0x09152B, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, hex(0x122747, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, hex(0x1E426F, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, hex(0x315486, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, hex(0x101F39, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, hex(0x172A49, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, hex(0x203C65, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, hex(0x2B4F80, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, hex(0x172A49, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hex(0x244777, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, hex(0x2B74F5, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Header, hex(0x1A345A, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, hex(0x254A7C, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Separator, hex(0x355987, 0.72f));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, hex(0x18345D, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, hex(0x355987, 0.72f));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, hex(0x29466F, 0.45f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, hex(0x10203A, 0.42f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, hex(0x1A2D4B, 0.48f));

    // Явно используем основной шрифт интерфейса: попап и вкладки не меняют его масштаб.
    ImGui::PushFont(g_fontRegular ? g_fontRegular : ImGui::GetFont());
    const bool visible = ImGui::Begin("Настройки##controls", &settingsOpen_,
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    if (visible) {
        ImGui::TextColored(hex(0xAFC8F8), "Настройте управление и действия приложения");
        ImGui::TextDisabled("Выберите вкладку и нажмите на назначение, чтобы переназначить его. Esc отменяет ожидание.");
        ImGui::Dummy(ImVec2(0.0f, 5.0f));

        const float footerHeight = 48.0f;
        ImGui::BeginChild("##controlSettingsContent", ImVec2(0.0f, -footerHeight), false,
            ImGuiWindowFlags_AlwaysVerticalScrollbar);

        const ImGuiTableFlags tableFlags = ImGuiTableFlags_BordersInnerH |
            ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;

        if (ImGui::BeginTabBar("##controlSettingsTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
            if (ImGui::BeginTabItem("Клавиатура")) {
                ImGui::TextDisabled("Назначения восьми кнопок Dendy для клавиатуры.");
                ImGui::Dummy(ImVec2(0.0f, 5.0f));

                if (ImGui::BeginTable("##keyboardBindingsTable", 2, tableFlags)) {
                    ImGui::TableSetupColumn("Действие", ImGuiTableColumnFlags_WidthStretch, 0.85f);
                    ImGui::TableSetupColumn("Клавиша", ImGuiTableColumnFlags_WidthStretch, 1.15f);
                    ImGui::TableHeadersRow();
                    for (int i = 0; i < 8; ++i) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(Controller::buttonName(i));
                        ImGui::TableSetColumnIndex(1);

                        const bool waiting = Controller::captureActive() &&
                            Controller::captureDevice() == Controller::DeviceKind::Keyboard &&
                            Controller::captureTarget() == i;
                        const std::string label = waiting
                            ? "Нажмите клавишу..." : Controller::bindingName(Controller::keyboardBinding(i));
                        ImGui::PushID(3000 + i);
                        const float width = ImGui::GetContentRegionAvail().x;
                        if (ImGui::Button((label + "##keyboard").c_str(), ImVec2(width, 30.0f)))
                            Controller::beginCapture(Controller::DeviceKind::Keyboard, i, 0);
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Геймпад")) {
                ImGui::TextDisabled("Кнопки, крестовина, стики и действия приложения назначаются отдельно от клавиатуры.");
                ImGui::Dummy(ImVec2(0.0f, 5.0f));

                auto drawGamepadBinding = [&](int target, int slot) {
                    const Controller::Binding binding = Controller::gamepadBinding(target, slot);
                    const bool waiting = Controller::captureActive() &&
                        Controller::captureDevice() == Controller::DeviceKind::Gamepad &&
                        Controller::captureTarget() == target && Controller::captureSlot() == slot;
                    const std::string label = waiting ? "Нажмите кнопку..." :
                        (binding.kind == Controller::BindingKind::None ? "Не назначено" : Controller::bindingName(binding));
                    ImGui::PushID(target * 10 + slot + 4000);
                    const float width = ImGui::GetContentRegionAvail().x;
                    if (ImGui::Button((label + "##gamepadBinding").c_str(), ImVec2(width, 29.0f)))
                        Controller::beginCapture(Controller::DeviceKind::Gamepad, target, slot);
                    ImGui::PopID();
                };

                if (ImGui::BeginTable("##gamepadBindingsTable", 3, tableFlags)) {
                    ImGui::TableSetupColumn("Действие", ImGuiTableColumnFlags_WidthStretch, 0.85f);
                    ImGui::TableSetupColumn("Назначение 1", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    ImGui::TableSetupColumn("Назначение 2", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    ImGui::TableHeadersRow();

                    for (int i = 0; i < 8; ++i) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(Controller::buttonName(i));
                        ImGui::TableSetColumnIndex(1);
                        drawGamepadBinding(i, 0);
                        ImGui::TableSetColumnIndex(2);
                        drawGamepadBinding(i, 1);
                    }

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::PushStyleColor(ImGuiCol_Text, hex(0x91B9F5));
                    ImGui::TextUnformatted("Действия приложения");
                    ImGui::PopStyleColor();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextDisabled("Геймпад");
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextDisabled("Доп. назначение");

                    for (int i = 0; i < static_cast<int>(Controller::Action::Count); ++i) {
                        const int target = 8 + i;
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(Controller::actionName(i));
                        ImGui::TableSetColumnIndex(1);
                        drawGamepadBinding(target, 0);
                        ImGui::TableSetColumnIndex(2);
                        drawGamepadBinding(target, 1);
                    }
                    ImGui::EndTable();
                }

                if (!Controller::captureStatus().empty()) {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    const ImVec4 statusColor = Controller::captureActive() ? hex(0x8DBBFF) : hex(0x9FB3D4);
                    ImGui::TextColored(statusColor, "%s", Controller::captureStatus().c_str());
                }

                ImGui::Dummy(ImVec2(0.0f, 10.0f));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, 5.0f));
                ImGui::TextColored(hex(0xAFC8F8), "Настройки геймпада");
                ImGui::TextDisabled("Мёртвая зона аналоговых стиков и состояние подключённых устройств.");

                int deadZoneValue = Controller::deadZone();
                ImGui::SetNextItemWidth(std::min(380.0f, ImGui::GetContentRegionAvail().x));
                if (ImGui::SliderInt("Мёртвая зона стиков", &deadZoneValue, 1000, 20000, "%d"))
                    Controller::setDeadZone(deadZoneValue);
                ImGui::SameLine();
                ImGui::TextDisabled("%d / 32767", Controller::deadZone());

                const int gamepadCount = Controller::connectedGamepadCount();
                ImGui::TextColored(hex(0xD5E3FF), "Подключено геймпадов: %d", gamepadCount);
                if (gamepadCount == 0) {
                    ImGui::TextDisabled("Геймпад не обнаружен. Подключите устройство, чтобы настроить его кнопки.");
                } else {
                    for (int deviceIndex = 0; deviceIndex < gamepadCount; ++deviceIndex) {
                        const std::string deviceName = Controller::connectedGamepadName(deviceIndex);
                        const char* deviceType = Controller::connectedGamepadIsMapped(deviceIndex)
                            ? "GameController" : "Joystick";
                        ImGui::BulletText("%s  (%s)", deviceName.c_str(), deviceType);
                    }
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::EndChild();
        ImGui::Separator();
        if (ImGui::Button("Сбросить по умолчанию", ImVec2(190.0f, 32.0f))) {
            Controller::resetDefaults();
            Controller::cancelCapture();
            setStatus("Управление сброшено к настройкам по умолчанию", false);
        }
        ImGui::SameLine();
        if (ImGui::Button("Сохранить", ImVec2(112.0f, 32.0f))) {
            if (Controller::saveConfig()) setStatus("Настройки управления сохранены в controls.json", false);
            else setStatus("Не удалось сохранить controls.json", true);
        }
        ImGui::SameLine();
        if (ImGui::Button("Закрыть", ImVec2(92.0f, 32.0f))) {
            Controller::cancelCapture();
            settingsOpen_ = false;
        }
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleColor(19);
    ImGui::PopStyleVar(6);
    if (!settingsOpen_) Controller::cancelCapture();
}

// ---------------------------------------------------------------------------
// Модальные окна (переименование и удаление)
// ---------------------------------------------------------------------------
void LibraryUI::drawPopups(Library& lib) {
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    const ImGuiWindowFlags pflags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;

    if (openRename_) {
        ImGui::OpenPopup("##rename");
        openRename_ = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 22.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
    const bool renameOpen = ImGui::BeginPopupModal("##rename", nullptr, pflags);
    ImGui::PopStyleVar(2);
    if (renameOpen) {
        ImGui::PushFont(g_fontBold);
        ImGui::TextUnformatted("Переименовать игру");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 6.0f));

        if (focusRename_) {
            ImGui::SetKeyboardFocusHere();
            focusRename_ = false;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool enter = ImGui::InputText("##name", renameBuf_, sizeof(renameBuf_),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Dummy(ImVec2(0, 8.0f));

        const float bw = (ImGui::GetContentRegionAvail().x - 12.0f) * 0.5f;
        const bool ok = styledButton("Сохранить", bw, 38.0f, BtnKind::Primary) || enter;
        ImGui::SameLine(0, 12.0f);
        const bool cancel = styledButton("Отмена", bw, 38.0f, BtnKind::Secondary) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (ok) {
            if (renameIndex_ >= 0 && static_cast<size_t>(renameIndex_) < lib.size()) {
                lib.rename(static_cast<size_t>(renameIndex_), renameBuf_);
                if (!lib.save()) setStatus(lib.lastError(), true);
            }
            renameIndex_ = -1;
            ImGui::CloseCurrentPopup();
        }
        else if (cancel) {
            renameIndex_ = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (openDelete_) {
        ImGui::OpenPopup("##delete");
        openDelete_ = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 22.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
    const bool deleteOpen = ImGui::BeginPopupModal("##delete", nullptr, pflags);
    ImGui::PopStyleVar(2);
    if (deleteOpen) {
        ImGui::PushFont(g_fontBold);
        ImGui::TextUnformatted("Удалить игру?");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 6.0f));
        if (deleteIndex_ >= 0 && static_cast<size_t>(deleteIndex_) < lib.size()) {
            ImGui::TextWrapped("Убрать «%s» из библиотеки?", lib.at(static_cast<size_t>(deleteIndex_)).title.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, kMutedColor);
            ImGui::TextWrapped("Сам ROM-файл на диске удалён не будет.");
            ImGui::PopStyleColor();
        }
        else {
            ImGui::TextUnformatted("Игра не найдена.");
        }
        ImGui::Dummy(ImVec2(0, 10.0f));

        const float bw = (ImGui::GetContentRegionAvail().x - 12.0f) * 0.5f;
        const bool yes = styledButton("Удалить", bw, 38.0f, BtnKind::Danger);
        ImGui::SameLine(0, 12.0f);
        const bool no = styledButton("Отмена", bw, 38.0f, BtnKind::Secondary) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (yes) {
            if (deleteIndex_ >= 0 && static_cast<size_t>(deleteIndex_) < lib.size()) {
                lib.remove(static_cast<size_t>(deleteIndex_));
                if (!lib.save()) setStatus(lib.lastError(), true);
                else setStatus("Игра удалена из списка", false);
            }
            deleteIndex_ = -1;
            ImGui::CloseCurrentPopup();
        }
        else if (no) {
            deleteIndex_ = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// Оверлей поверх игры: две круглые стеклянные кнопки в углу (домой и сброс) и мягкое свечение
// из этого угла. Без панели и подписей; плавно появляется и исчезает (visible).
// Игровой процесс не затрагивается.
// ---------------------------------------------------------------------------
OverlayAction drawGameOverlay(const std::string& title, int fps, bool visible) {
    (void)title; // название игры уже в заголовке окна; на оверлее подписей нет
    ImGuiIO& io = ImGui::GetIO();

    // Плавное появление/исчезновение (~0,22 с)
    static float s_fade = 0.0f;
    s_fade = clamp01(s_fade + (visible ? 1.0f : -1.0f) * io.DeltaTime / 0.22f);
    if (s_fade <= 0.0f && !visible) return OverlayAction::None;
    const float fade = easeOutCubic(s_fade);

    OverlayAction action = OverlayAction::None;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(300.0f, 300.0f)); // область свечения: радиус не больше стороны окна
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.001f, fade));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##overlay", nullptr, flags);
    ImGui::PopStyleVar(2);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();

    // Свечение из угла: много слабых слоёв -> мягкий градиент без видимых границ
    for (int i = 0; i < 14; ++i) {
        const float k = static_cast<float>(i) / 13.0f;
        dl->AddCircleFilled(wp, 280.0f * (1.0f - k * 0.92f), U32(hex(0x2F6BFF, 0.020f)), 72);
    }
    for (int i = 0; i < 8; ++i) { // дополнительное свечение вокруг самих кнопок
        const float k = static_cast<float>(i) / 8.0f;
        dl->AddCircleFilled(ImVec2(wp.x + 78.0f, wp.y + 46.0f), 130.0f * (1.0f - k * 0.9f),
            U32(hex(0x4C8DFF, 0.012f)), 64);
    }

    const float radius = 23.0f;

    // Круглая стеклянная кнопка с плавным наведением; kind: 0 - домик, 1 - круговая стрелка (сброс)
    auto roundButton = [&](const char* id, ImVec2 center, int kind, const char* tip) -> bool {
        ImGui::SetCursorScreenPos(ImVec2(center.x - radius, center.y - radius));
        bool clicked = ImGui::InvisibleButton(id, ImVec2(radius * 2.0f, radius * 2.0f));
        const float dx = io.MousePos.x - center.x;
        const float dy = io.MousePos.y - center.y;
        const bool inCircle = (dx * dx + dy * dy) <= (radius + 2.0f) * (radius + 2.0f);
        const bool hovered = ImGui::IsItemHovered() && inCircle;
        clicked = clicked && inCircle;
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("%s", tip);
        }

        ImGuiStorage* st = ImGui::GetStateStorage();
        const ImGuiID hid = ImGui::GetID(id);
        const float e = easeOutCubic(stepState(st, hid, hovered, 0.20f));

        // вращение стрелки: плавный довороты при наведении и полный оборот по клику
        const ImGuiID spinId = hid + 0x5151u;
        float spin = st->GetFloat(spinId, 0.0f);
        if (clicked && kind == 1) spin = 0.001f;
        if (spin > 0.0f) {
            spin += io.DeltaTime / 0.55f;
            if (spin >= 1.0f) spin = 0.0f;
        }
        st->SetFloat(spinId, spin);

        const float R = radius + 1.5f * e;
        // подсветка вокруг при наведении
        for (int k = 3; k >= 1; --k) {
            dl->AddCircleFilled(center, R + static_cast<float>(k) * 3.0f,
                U32(hex(0x4C8DFF, 0.07f * e)), 48);
        }
        dl->AddCircleFilled(center, R, U32(mix(hex(0x0B1325, 0.62f), hex(0x1B2C55, 0.90f), e)), 48);
        dl->AddCircle(center, R, U32(mix(hex(0x6FA0FF, 0.38f), hex(0xB6D2FF, 0.95f), e)), 48, 1.4f);
        // блик стекла по верхней дуге
        dl->PathArcTo(center, R - 2.5f, -kPi * 0.85f, -kPi * 0.15f, 20);
        dl->PathStroke(U32(ImVec4(1, 1, 1, 0.10f + 0.10f * e)), 0, 1.2f);

        const ImU32 ic = U32(ImVec4(1.0f, 1.0f, 1.0f, 0.88f + 0.12f * e));
        if (kind == 0) {
            // домик: крыша, стены, дверь
            const float cx = center.x, cy = center.y + 0.5f;
            const ImVec2 roof[3] = { ImVec2(cx - 9.5f, cy + 0.5f), ImVec2(cx, cy - 8.5f), ImVec2(cx + 9.5f, cy + 0.5f) };
            dl->AddPolyline(roof, 3, ic, 0, 2.0f);
            const ImVec2 walls[4] = { ImVec2(cx - 6.5f, cy - 2.0f), ImVec2(cx - 6.5f, cy + 8.0f),
                                      ImVec2(cx + 6.5f, cy + 8.0f), ImVec2(cx + 6.5f, cy - 2.0f) };
            dl->AddPolyline(walls, 4, ic, 0, 2.0f);
            dl->AddRectFilled(ImVec2(cx - 2.2f, cy + 3.0f), ImVec2(cx + 2.2f, cy + 8.0f), ic, 1.0f);
        }
        else {
            // круговая стрелка «обновить»: дуга ~300° и наконечник по ходу часовой стрелки
            const float rot = e * 0.5f + easeOutCubic(spin) * 2.0f * kPi;
            const float rr = 8.5f;
            const float a0 = -0.35f * kPi + rot;
            const float a1 = a0 + 1.62f * kPi;
            dl->PathArcTo(center, rr, a0, a1, 28);
            dl->PathStroke(ic, 0, 2.0f);
            const ImVec2 p(center.x + std::cos(a1) * rr, center.y + std::sin(a1) * rr);
            const ImVec2 t(-std::sin(a1), std::cos(a1)); // касательная (по часовой)
            const ImVec2 n(std::cos(a1), std::sin(a1));  // наружу
            dl->AddTriangleFilled(
                ImVec2(p.x + t.x * 5.0f, p.y + t.y * 5.0f),
                ImVec2(p.x + n.x * 4.6f - t.x * 1.2f, p.y + n.y * 4.6f - t.y * 1.2f),
                ImVec2(p.x - n.x * 4.6f - t.x * 1.2f, p.y - n.y * 4.6f - t.y * 1.2f), ic);
        }
        return clicked;
    };

    if (roundButton("##ovHome", ImVec2(wp.x + 20.0f + radius, wp.y + 20.0f + radius), 0, "В библиотеку (Esc)")) {
        action = OverlayAction::BackToLibrary;
    }
    if (roundButton("##ovReset", ImVec2(wp.x + 20.0f + radius * 3.0f + 14.0f, wp.y + 20.0f + radius), 1, "Сброс (R)")) {
        action = OverlayAction::Reset;
    }

    ImGui::End();
    ImGui::PopStyleVar(); // Alpha

    // FPS: маленький ненавязчивый счётчик в правом верхнем углу (с тенью для читаемости на любом фоне)
    {
        char fpsText[32];
        std::snprintf(fpsText, sizeof(fpsText), "%d FPS", fps);
        ImFont* f = g_fontRegular ? g_fontRegular : ImGui::GetFont();
        const float fs = f->FontSize * 0.85f;
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, fpsText);
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const ImVec2 p(vp->WorkPos.x + vp->WorkSize.x - ts.x - 18.0f, vp->WorkPos.y + 16.0f);
        fg->AddText(f, fs, ImVec2(p.x + 1.0f, p.y + 1.0f), C32(ImVec4(0, 0, 0, 0.55f * fade)), fpsText);
        fg->AddText(f, fs, p, C32(hex(0xD5E3FF, 0.80f * fade)), fpsText);
    }
    return action;
}
