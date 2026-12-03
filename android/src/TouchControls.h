#pragma once
#include <SDL.h>
#include <cstdint>

// Экранный геймпад: крестовина, A/B, Select/Start. Мультитач (SDL_FINGER*).
// На Android показывается всегда, на остальных ОС - после первого касания экрана.
namespace TouchControls {

void handleEvent(const SDL_Event& e);   // передавать все события SDL
void reset();                           // сбросить пальцы (смена режима, пауза)
uint8_t state();                        // маска кнопок Controller::Button
void draw();                            // нарисовать поверх кадра (внутри ImGui-кадра)
bool visible();

struct Rect { int x, y, w, h; };
// Где рисовать картинку игры (логические единицы). В вертикальном режиме с экранным геймпадом
// картинка прижата к верху, а геймпад занимает нижнюю часть; иначе картинка по центру.
Rect gameRect(float w, float h, int texW, int texH);

} // namespace TouchControls
