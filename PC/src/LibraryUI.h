#pragma once
#include <imgui.h>
#include <cstddef>
#include <cstdint>
#include <string>

struct SDL_Window;
struct ImGuiIO;
class Library;

// Окно библиотеки игр на Dear ImGui в стиле тёмного синего лаунчера
// с кинематографической анимацией (заставка, поэтапное появление, hover-эффекты, сцена запуска).
class LibraryUI {
public:
    // Загрузка шрифтов (Segoe UI / Arial с кириллицей). Вызывать до ImGui_ImplSDL2_Init.
    static void setupFonts(ImGuiIO& io);

    // Применение цветовой схемы и скруглений под референс
    static void applyTheme();

    // Рисует библиотеку. Возвращает индекс игры для запуска или -1.
    // Индекс возвращается только после завершения анимации запуска (~0,9 с):
    // последний кадр показывает "Загрузка игры...", пока main реально загружает ROM.
    int draw(Library& lib, SDL_Window* window);

    // Сообщение о статусе (ошибке или успешном действии)
    void setStatus(const std::string& text, bool isError);

private:
    void handleAddGame(Library& lib, SDL_Window* window);
    void drawBackground(float ww, float wh, float time, float zoom);
    void drawTopBar(float ww, SDL_Window* window);
    void drawIntro(float t, float ww, float wh);
    void drawLaunchScene(Library& lib, float tL, float ww, float wh);
    void drawPopups(Library& lib);
    void drawSettings();

    // --- статус ---
    std::string status_;
    bool        statusIsError_ = false;
    unsigned    statusUntil_ = 0;
    unsigned    statusStart_ = 0;

    // --- временная шкала анимаций ---
    bool        introStarted_ = false;
    bool        firstReveal_ = true;     // первое появление интерфейса (после заставки)
    unsigned    introStart_ = 0;
    unsigned    animStart_ = 0;
    unsigned    lastDrawTicks_ = 0;

    // --- адаптивное качество эффектов ---
    float       avgDt_ = 1.0f / 60.0f;
    bool        lowQuality_ = false;
    bool        fxFull_ = true;          // полный набор фоновых эффектов

    // --- параллакс фона (сглаженное положение мыши -1..1) ---
    float       parX_ = 0.0f;
    float       parY_ = 0.0f;

    // --- состояния элементов ---
    float       searchHoverT_ = 0.0f;
    float       searchFocusT_ = 0.0f;
    bool        searchActive_ = false;

    // --- контекстное меню карточки ---
    int         menuCard_ = -1;
    unsigned    menuStart_ = 0;

    // --- сцена запуска игры ---
    bool        launchActive_ = false;
    bool        launchReturned_ = false;
    unsigned    launchStart_ = 0;
    int         launchIndex_ = -1;
    ImVec2      launchCoverP0_ = ImVec2(0, 0);
    ImVec2      launchCoverSize_ = ImVec2(0, 0);
    ImVec2      launchBtnP0_ = ImVec2(0, 0);
    ImVec2      launchBtnSize_ = ImVec2(0, 0);

    // --- управление геймпадом в библиотеке ---
    uint8_t     padPrev_ = 0;            // предыдущее состояние кнопок (для фронтов нажатия)
    float       padHold_[4] = {};        // сколько удерживается: влево, вправо, вверх, вниз
    float       padRep_[4] = {};         // таймер автоповтора
    bool        padActive_ = false;      // выбор геймпадом виден (скрывается при движении мыши)
    int         selectedIndex_ = -1;     // выбранная игра (индекс в библиотеке)
    bool        scrollTargetValid_ = false;
    float       scrollTarget_ = 0.0f;

    // --- диалоги ---
    int  renameIndex_ = -1;
    char renameBuf_[256] = {};
    bool openRename_ = false;
    bool focusRename_ = false;

    int  deleteIndex_ = -1;
    bool openDelete_ = false;
    char searchBuf_[256] = {};
    bool settingsOpen_ = false;
};

enum class OverlayAction { None, BackToLibrary, Reset };

// Оверлей поверх игры: круглые кнопки "домой" и "сброс" со свечением из угла.
// Вызывать каждый кадр во время игры: visible=false плавно скрывает оверлей (и отключает кнопки).
OverlayAction drawGameOverlay(const std::string& title, int fps, bool visible = true);
