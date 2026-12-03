#include "TouchControls.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <imgui.h>

#include "Controller.h"

namespace {

struct Finger { SDL_FingerID id; float x, y; }; // x, y нормализованы 0..1
std::vector<Finger> g_fingers;

#ifdef __ANDROID__
bool g_visible = true;
#else
bool g_visible = false;
#endif

struct Layout {
    float dpadX, dpadY, dpadR;     // центр и радиус крестовины
    float aX, aY, bX, bY, btnR;    // кнопки A и B
    float selX, startX, pillY, pillW, pillH;
    float dpadHit = 1.5f;          // радиус зоны крестовины в долях dpadR
};

bool isPortrait(float w, float h) { return h > w * 1.15f; }

Layout makeLayout(float w, float h) {
    Layout L{};
    if (isPortrait(w, h)) {
        // Вертикальный режим: картинка сверху, геймпад в нижней части (размеры от ширины экрана)
        const float m = 0.05f * w;
        L.dpadR = 0.22f * w;
        L.dpadX = m + L.dpadR;
        L.dpadY = h - 0.07f * h - L.dpadR;      // запас снизу под жест "домой"
        L.dpadHit = 1.25f;

        L.btnR = 0.095f * w;
        L.bX = w - m - 3.4f * L.btnR;
        L.bY = L.dpadY + 0.5f * L.btnR;
        L.aX = w - m - 1.0f * L.btnR;
        L.aY = L.bY - 1.5f * L.btnR;

        L.pillW = 0.30f * w;
        L.pillH = 0.075f * w;
        L.pillY = L.dpadY - L.dpadR - L.pillH * 1.8f;
        L.selX = w * 0.5f - L.pillW * 0.65f;
        L.startX = w * 0.5f + L.pillW * 0.65f;
        return L;
    }
    const float m = 0.05f * h;
    // Свободные поля по бокам от картинки игры (256x240): геймпад по возможности умещается в них
    const float bar = (w - h * (256.0f / 240.0f)) * 0.5f;
    L.dpadR = std::max(0.15f * h, std::min(0.21f * h, (bar - m * 1.2f) * 0.5f));
    L.dpadX = m + L.dpadR;
    L.dpadY = h - m - L.dpadR;

    L.btnR = std::max(0.07f * h, std::min(0.085f * h, (bar - m) / 4.4f));
    L.bX = w - m - 3.4f * L.btnR;
    L.bY = h - m - 1.1f * L.btnR;
    L.aX = w - m - 1.0f * L.btnR;
    L.aY = L.bY - 1.5f * L.btnR;

    L.pillW = 0.17f * h;
    L.pillH = 0.065f * h;
    L.pillY = h - m - L.pillH * 0.5f;
    L.selX = w * 0.5f - L.pillW * 0.65f;
    L.startX = w * 0.5f + L.pillW * 0.65f;
    return L;
}

bool inCircle(float px, float py, float cx, float cy, float r) {
    const float dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

bool inPill(float px, float py, float cx, float cy, float w, float h) {
    return std::fabs(px - cx) <= w * 0.65f && std::fabs(py - cy) <= h * 0.9f; // с запасом
}

uint8_t computeState(float w, float h) {
    const Layout L = makeLayout(w, h);
    uint8_t st = 0;
    for (const Finger& f : g_fingers) {
        const float px = f.x * w, py = f.y * h;

        // крестовина (с запасом по радиусу, мёртвая зона в центре)
        const float dx = px - L.dpadX, dy = py - L.dpadY;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= L.dpadR * L.dpadHit) {
            const float thr = L.dpadR * 0.30f;
            if (dist > L.dpadR * 0.12f) {
                if (dx < -thr) st |= Controller::Left;
                if (dx > thr)  st |= Controller::Right;
                if (dy < -thr) st |= Controller::Up;
                if (dy > thr)  st |= Controller::Down;
            }
        }
        if (inCircle(px, py, L.aX, L.aY, L.btnR * 1.5f)) st |= Controller::A;
        if (inCircle(px, py, L.bX, L.bY, L.btnR * 1.5f)) st |= Controller::B;
        if (inPill(px, py, L.selX, L.pillY, L.pillW, L.pillH))   st |= Controller::Select;
        if (inPill(px, py, L.startX, L.pillY, L.pillW, L.pillH)) st |= Controller::Start;
    }
    return st;
}

void drawLabel(ImDrawList* dl, ImVec2 center, float size, ImU32 col, const char* text) {
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(size, 10000.0f, 0.0f, text);
    dl->AddText(font, size, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), col, text);
}

} // namespace

namespace TouchControls {

void handleEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION: {
        g_visible = true;
        bool found = false;
        for (Finger& f : g_fingers) {
            if (f.id == e.tfinger.fingerId) { f.x = e.tfinger.x; f.y = e.tfinger.y; found = true; break; }
        }
        if (!found) g_fingers.push_back({ e.tfinger.fingerId, e.tfinger.x, e.tfinger.y });
        break;
    }
    case SDL_FINGERUP:
        g_fingers.erase(std::remove_if(g_fingers.begin(), g_fingers.end(),
            [&](const Finger& f) { return f.id == e.tfinger.fingerId; }), g_fingers.end());
        break;
    default:
        break;
    }
}

void reset() { g_fingers.clear(); }

bool visible() { return g_visible; }

Rect gameRect(float w, float h, int texW, int texH) {
    if (g_visible && isPortrait(w, h)) {
        float gw = w;
        float gh = w * static_cast<float>(texH) / static_cast<float>(texW);
        const float maxH = h * 0.52f;
        if (gh > maxH) { gh = maxH; gw = gh * static_cast<float>(texW) / static_cast<float>(texH); }
        const float controlsH = std::min(h * 0.42f, w);
        const float areaH = h - controlsH;
        const float y = std::max(0.04f * h, (areaH - gh) * 0.5f);
        return Rect{ static_cast<int>(std::lround((w - gw) * 0.5f)), static_cast<int>(std::lround(y)),
                     std::max(1, static_cast<int>(std::lround(gw))), std::max(1, static_cast<int>(std::lround(gh))) };
    }
    const float scale = std::min(w / static_cast<float>(texW), h / static_cast<float>(texH));
    const int dw = std::max(1, static_cast<int>(std::lround(texW * scale)));
    const int dh = std::max(1, static_cast<int>(std::lround(texH * scale)));
    return Rect{ (static_cast<int>(w) - dw) / 2, (static_cast<int>(h) - dh) / 2, dw, dh };
}

uint8_t state() {
    if (!g_visible || g_fingers.empty()) return 0;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (ds.x <= 0.0f || ds.y <= 0.0f) return 0;
    return computeState(ds.x, ds.y);
}

void draw() {
    if (!g_visible) return;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (ds.x <= 0.0f || ds.y <= 0.0f) return;

    const Layout L = makeLayout(ds.x, ds.y);
    const uint8_t st = computeState(ds.x, ds.y);
    ImDrawList* dl = ImGui::GetForegroundDrawList();

    auto col = [](bool pressed, float base = 0.30f) {
        return ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, pressed ? 0.65f : base));
    };
    const ImU32 outline = ImGui::GetColorU32(ImVec4(1, 1, 1, 0.45f));
    const float lw = std::max(1.5f, ds.y * 0.004f);

    // --- крестовина ---
    {
        const float arm = L.dpadR * 0.36f;   // половина толщины перекладины
        const float len = L.dpadR;           // длина от центра
        const ImVec2 c(L.dpadX, L.dpadY);
        const float rnd = arm * 0.5f;
        // фон-подложка
        dl->AddCircleFilled(c, L.dpadR * 1.05f, ImGui::GetColorU32(ImVec4(0, 0, 0, 0.18f)), 48);
        // вертикальная и горизонтальная перекладины (подсвечиваются при нажатии)
        dl->AddRectFilled(ImVec2(c.x - arm, c.y - len), ImVec2(c.x + arm, c.y + len), col(false), rnd);
        dl->AddRectFilled(ImVec2(c.x - len, c.y - arm), ImVec2(c.x + len, c.y + arm), col(false), rnd);
        const float s = len * 0.95f;
        if (st & Controller::Up)    dl->AddRectFilled(ImVec2(c.x - arm, c.y - s), ImVec2(c.x + arm, c.y - arm * 0.2f), col(true), rnd);
        if (st & Controller::Down)  dl->AddRectFilled(ImVec2(c.x - arm, c.y + arm * 0.2f), ImVec2(c.x + arm, c.y + s), col(true), rnd);
        if (st & Controller::Left)  dl->AddRectFilled(ImVec2(c.x - s, c.y - arm), ImVec2(c.x - arm * 0.2f, c.y + arm), col(true), rnd);
        if (st & Controller::Right) dl->AddRectFilled(ImVec2(c.x + arm * 0.2f, c.y - arm), ImVec2(c.x + s, c.y + arm), col(true), rnd);
        dl->AddRect(ImVec2(c.x - arm, c.y - len), ImVec2(c.x + arm, c.y + len), outline, rnd, 0, lw);
        dl->AddRect(ImVec2(c.x - len, c.y - arm), ImVec2(c.x + len, c.y + arm), outline, rnd, 0, lw);
    }

    // --- A / B ---
    auto drawRound = [&](float x, float y, bool pressed, const char* label) {
        const ImVec2 c(x, y);
        dl->AddCircleFilled(c, L.btnR, col(pressed), 40);
        dl->AddCircle(c, L.btnR, outline, 40, lw);
        drawLabel(dl, c, L.btnR * 0.95f, ImGui::GetColorU32(ImVec4(1, 1, 1, pressed ? 0.95f : 0.75f)), label);
    };
    drawRound(L.bX, L.bY, (st & Controller::B) != 0, "B");
    drawRound(L.aX, L.aY, (st & Controller::A) != 0, "A");

    // --- Select / Start ---
    auto drawPill = [&](float x, bool pressed, const char* label) {
        const ImVec2 p0(x - L.pillW * 0.5f, L.pillY - L.pillH * 0.5f);
        const ImVec2 p1(x + L.pillW * 0.5f, L.pillY + L.pillH * 0.5f);
        dl->AddRectFilled(p0, p1, col(pressed), L.pillH * 0.5f);
        dl->AddRect(p0, p1, outline, L.pillH * 0.5f, 0, lw);
        drawLabel(dl, ImVec2(x, L.pillY), L.pillH * 0.62f, ImGui::GetColorU32(ImVec4(1, 1, 1, pressed ? 0.95f : 0.75f)), label);
    };
    drawPill(L.selX, (st & Controller::Select) != 0, "SELECT");
    drawPill(L.startX, (st & Controller::Start) != 0, "START");
}

} // namespace TouchControls
