#pragma once
#include <imgui.h>
#include <cstddef>
#include <cstdint>
#include <string>

struct SDL_Window;
struct ImGuiIO;
class Library;

class LibraryUI {
public:
    static void setupFonts(ImGuiIO& io);
    static void applyTheme();
    int draw(Library& lib, SDL_Window* window);
    void setStatus(const std::string& text, bool isError);

private:
    void handleAddGame(Library& lib, SDL_Window* window);
    void drawBackground(float ww, float wh, float time, float zoom);
    void drawTopBar(float ww, SDL_Window* window);
    void drawIntro(float t, float ww, float wh);
    void drawLaunchScene(Library& lib, float tL, float ww, float wh);
    void drawPopups(Library& lib);

    std::string status_;
    bool        statusIsError_ = false;
    unsigned    statusUntil_ = 0;
    unsigned    statusStart_ = 0;

    bool        introStarted_ = false;
    bool        firstReveal_ = true;
    unsigned    introStart_ = 0;
    unsigned    animStart_ = 0;
    unsigned    lastDrawTicks_ = 0;

    float       avgDt_ = 1.0f / 60.0f;
    bool        lowQuality_ = false;
    bool        fxFull_ = true;

    float       parX_ = 0.0f;
    float       parY_ = 0.0f;

    float       searchHoverT_ = 0.0f;
    float       searchFocusT_ = 0.0f;
    bool        searchActive_ = false;

    int         menuCard_ = -1;
    unsigned    menuStart_ = 0;

    bool        launchActive_ = false;
    bool        launchReturned_ = false;
    unsigned    launchStart_ = 0;
    int         launchIndex_ = -1;
    ImVec2      launchCoverP0_ = ImVec2(0, 0);
    ImVec2      launchCoverSize_ = ImVec2(0, 0);
    ImVec2      launchBtnP0_ = ImVec2(0, 0);
    ImVec2      launchBtnSize_ = ImVec2(0, 0);

    uint8_t     padPrev_ = 0;
    float       padHold_[4] = {};
    float       padRep_[4] = {};
    bool        padActive_ = false;
    int         selectedIndex_ = -1;
    bool        scrollTargetValid_ = false;
    float       scrollTarget_ = 0.0f;

    int  renameIndex_ = -1;
    char renameBuf_[256] = {};
    bool openRename_ = false;
    bool focusRename_ = false;

    int  deleteIndex_ = -1;
    bool openDelete_ = false;
    char searchBuf_[256] = {};
};

enum class OverlayAction { None, BackToLibrary, Reset };

OverlayAction drawGameOverlay(const std::string& title, int fps, bool visible = true);