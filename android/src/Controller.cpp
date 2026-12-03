#include "Controller.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace {
using json = nlohmann::json;
int g_deadZone = 8000;
uint8_t g_touchState = 0;
uint8_t g_lastPolled = 0;
constexpr int kDendyCount = 8;
constexpr int kActionCount = static_cast<int>(Controller::Action::Count);
constexpr int kTargetCount = kDendyCount + kActionCount;

struct Device {
    SDL_JoystickID id = -1;
    SDL_GameController* gc = nullptr;
    SDL_Joystick* joy = nullptr;
};
std::vector<Device> g_devices;
std::array<SDL_Scancode, kDendyCount> g_keys{};
std::array<std::array<Controller::Binding, 2>, kTargetCount> g_pad{};
std::array<bool, kActionCount> g_actionDown{};
std::array<bool, kActionCount> g_actionPrev{};
bool g_capture = false;
Controller::DeviceKind g_captureDevice = Controller::DeviceKind::Keyboard;
int g_captureTarget = -1;
int g_captureSlot = 0;
std::string g_captureStatus;

int targetIndexForAction(int i) { return kDendyCount + i; }

bool isOpen(SDL_JoystickID id) {
    return std::any_of(g_devices.begin(), g_devices.end(), [id](const Device& d) { return d.id == id; });
}

void addDevice(int index) {
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    if (id < 0 || isOpen(id)) return;
    if (SDL_IsGameController(index)) {
        if (SDL_GameController* gc = SDL_GameControllerOpen(index)) {
            Device d; d.id = id; d.gc = gc; g_devices.push_back(d);
            SDL_Log("Геймпад подключён: %s", SDL_GameControllerName(gc) ? SDL_GameControllerName(gc) : "?");
            return;
        }
    }
    if (SDL_Joystick* joy = SDL_JoystickOpen(index)) {
        Device d; d.id = id; d.joy = joy; g_devices.push_back(d);
        SDL_Log("Joystick подключён: %s", SDL_JoystickName(joy) ? SDL_JoystickName(joy) : "?");
    } else SDL_Log("Не удалось открыть геймпад: %s", SDL_GetError());
}

void closeDevice(Device& d) {
    if (d.gc) { SDL_GameControllerClose(d.gc); d.gc = nullptr; }
    if (d.joy) { SDL_JoystickClose(d.joy); d.joy = nullptr; }
}
void removeDevice(SDL_JoystickID id) {
    for (auto it = g_devices.begin(); it != g_devices.end(); ++it) {
        if (it->id == id) { closeDevice(*it); g_devices.erase(it); return; }
    }
}

std::string configPath() {
#ifdef __ANDROID__
    // SDL_GetBasePath на Android не поддерживается; пишем во внутреннюю папку приложения
    if (const char* internal = SDL_AndroidGetInternalStoragePath())
        return std::string(internal) + "/controls.json";
#endif
    char* base = SDL_GetBasePath();
    if (!base) return "controls.json";
    std::string path = std::string(base) + "controls.json";
    SDL_free(base);
    return path;
}

void setBindingRaw(int target, int slot, const Controller::Binding& b) {
    if (target >= 0 && target < kTargetCount && slot >= 0 && slot < 2) g_pad[target][slot] = b;
}

bool bindingConflict(const Controller::Binding& b, int target, int slot, bool keyboard) {
    if (b.kind == Controller::BindingKind::None) return false;
    if (keyboard) {
        for (int i = 0; i < kDendyCount; ++i) if (i != target && g_keys[i] == b.index) return true;
        return false;
    }
    // Одну физическую кнопку разрешено использовать в разных контекстах:
    // например, D-pad одновременно управляет игрой и перемещает выбор в библиотеке.
    // Конфликт проверяется только внутри группы кнопок Dendy или действий приложения.
    const int groupBegin = target < kDendyCount ? 0 : kDendyCount;
    const int groupEnd = target < kDendyCount ? kDendyCount : kTargetCount;
    for (int t = groupBegin; t < groupEnd; ++t) {
        for (int s = 0; s < 2; ++s) {
            if (t == target && s == slot) continue;
            if (g_pad[t][s] == b) return true;
        }
    }
    return false;
}

bool bindingActive(const Controller::Binding& b, const Device& d) {
    using K = Controller::BindingKind;
    switch (b.kind) {
    case K::GameControllerButton:
        return d.gc && b.index >= 0 && b.index < SDL_CONTROLLER_BUTTON_MAX &&
            SDL_GameControllerGetButton(d.gc, static_cast<SDL_GameControllerButton>(b.index)) != 0;
    case K::GameControllerAxis:
        return d.gc && b.index >= 0 && b.index < SDL_CONTROLLER_AXIS_MAX &&
            (SDL_GameControllerGetAxis(d.gc, static_cast<SDL_GameControllerAxis>(b.index)) * b.direction > g_deadZone);
    case K::JoystickButton:
        return d.joy && b.index >= 0 && b.index < SDL_JoystickNumButtons(d.joy) && SDL_JoystickGetButton(d.joy, b.index) != 0;
    case K::JoystickHat:
        if (!d.joy || b.index < 0 || b.index >= SDL_JoystickNumHats(d.joy)) return false;
        return (SDL_JoystickGetHat(d.joy, b.index) & static_cast<Uint8>(b.direction)) != 0;
    case K::JoystickAxis:
        return d.joy && b.index >= 0 && b.index < SDL_JoystickNumAxes(d.joy) &&
            (SDL_JoystickGetAxis(d.joy, b.index) * b.direction > g_deadZone);
    default: return false;
    }
}

bool targetDown(int target) {
    if (target < 0 || target >= kTargetCount) return false;
    for (const Device& d : g_devices) {
        for (const auto& b : g_pad[target]) if (bindingActive(b, d)) return true;
        bool hasCustomRawBinding = false;
        for (const auto& binding : g_pad[target]) {
            if (binding.kind == Controller::BindingKind::JoystickButton ||
                binding.kind == Controller::BindingKind::JoystickHat ||
                binding.kind == Controller::BindingKind::JoystickAxis) hasCustomRawBinding = true;
        }
        if (d.joy && target < kDendyCount && !hasCustomRawBinding) {
            const int buttons = SDL_JoystickNumButtons(d.joy);
            const int hats = SDL_JoystickNumHats(d.joy);
            const int axes = SDL_JoystickNumAxes(d.joy);
            if (target < 4) {
                if (hats > 0) {
                    const Uint8 h = SDL_JoystickGetHat(d.joy, 0);
                    const Uint8 mask[4] = { SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT };
                    if (h & mask[target]) return true;
                }
                if (axes >= 2) {
                    const int value = SDL_JoystickGetAxis(d.joy, target < 2 ? 1 : 0);
                    const int direction = (target == 0 || target == 2) ? -1 : 1;
                    if (value * direction > g_deadZone) return true;
                }
            } else {
                const int selectButton = buttons >= 10 ? 8 : 6;
                const int startButton = buttons >= 10 ? 9 : 7;
                if (target == 4) {
                    if ((buttons > 1 && SDL_JoystickGetButton(d.joy, 1)) ||
                        (buttons > 3 && SDL_JoystickGetButton(d.joy, 3))) return true;
                } else if (target == 5) {
                    if ((buttons > 0 && SDL_JoystickGetButton(d.joy, 0)) ||
                        (buttons > 2 && SDL_JoystickGetButton(d.joy, 2))) return true;
                } else {
                    const int button = target == 6 ? startButton : selectButton;
                    if (button >= 0 && button < buttons && SDL_JoystickGetButton(d.joy, button)) return true;
                }
            }
        }
    }
    return false;
}

uint8_t readGamepads() {
    uint8_t state = 0;
    for (int i = 0; i < kDendyCount; ++i) if (targetDown(i)) {
        static constexpr uint8_t bits[kDendyCount] = {
            Controller::Up, Controller::Down, Controller::Left, Controller::Right,
            Controller::A, Controller::B, Controller::Start, Controller::Select
        };
        state |= bits[i];
    }
    return state;
}

uint8_t readKeyboard() {
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    uint8_t state = 0;
    static constexpr uint8_t bits[kDendyCount] = {
        Controller::Up, Controller::Down, Controller::Left, Controller::Right,
        Controller::A, Controller::B, Controller::Start, Controller::Select
    };
    for (int i = 0; i < kDendyCount; ++i) {
        const SDL_Scancode sc = g_keys[i];
        if (sc > SDL_SCANCODE_UNKNOWN && sc < SDL_NUM_SCANCODES && keys[sc]) state |= bits[i];
    }
    return state;
}

Controller::Binding make(Controller::BindingKind kind, int index, int direction = 0) {
    Controller::Binding b; b.kind = kind; b.index = index; b.direction = direction; return b;
}

void setCaptureBinding(const Controller::Binding& b) {
    if (!g_capture || g_captureTarget < 0) return;
    std::string error;
    bool ok = false;
    if (g_captureDevice == Controller::DeviceKind::Keyboard) {
        ok = Controller::setKeyboardBinding(g_captureTarget, b, error);
    } else {
        ok = Controller::setGamepadBinding(g_captureTarget, g_captureSlot, b, error);
    }
    g_captureStatus = ok ? "Назначение обновлено" : error;
    g_capture = false;
}

void saveBinding(json& arr, const Controller::Binding& b) {
    arr = json{{"kind", static_cast<int>(b.kind)}, {"index", b.index}, {"direction", b.direction}};
}
Controller::Binding readBinding(const json& j) {
    Controller::Binding b;
    if (!j.is_object()) return b;
    const int kind = j.value("kind", 0);
    if (kind < 0 || kind > static_cast<int>(Controller::BindingKind::JoystickAxis)) return b;
    b.kind = static_cast<Controller::BindingKind>(kind);
    b.index = j.value("index", -1);
    b.direction = j.value("direction", 0);
    return b;
}
} // namespace

void Controller::resetDefaults() {
    g_deadZone = 8000;
    g_keys = { SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
               SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_RETURN, SDL_SCANCODE_RSHIFT };
    for (auto& target : g_pad) { target[0] = Binding{}; target[1] = Binding{}; }
    using K = BindingKind;
    const int gcDirs[4] = { SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                           SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
    const int axis[4] = { SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_LEFTY,
                          SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTX };
    const int dirs[4] = { -1, 1, -1, 1 };
    for (int i = 0; i < 4; ++i) {
        g_pad[i][0] = make(K::GameControllerButton, gcDirs[i]);
        g_pad[i][1] = make(K::GameControllerAxis, axis[i], dirs[i]);
    }
    g_pad[4][0] = make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_A);
    g_pad[5][0] = make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_X);
    g_pad[5][1] = make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_B);
    g_pad[6][0] = make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_START);
    g_pad[7][0] = make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_BACK);
    // Для сырых Joystick стандартная раскладка дополнительно читается в targetDown().

    // Действия приложения повторяют привычную раскладку контроллера:
    // крестовина отвечает за навигацию, Start запускает игру,
    // Guide возвращает в библиотеку, Y сбрасывает текущую игру.
    g_pad[targetIndexForAction(static_cast<int>(Action::BackToLibrary))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_GUIDE);
    g_pad[targetIndexForAction(static_cast<int>(Action::ResetGame))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_Y);
    g_pad[targetIndexForAction(static_cast<int>(Action::NavUp))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_DPAD_UP);
    g_pad[targetIndexForAction(static_cast<int>(Action::NavDown))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    g_pad[targetIndexForAction(static_cast<int>(Action::NavLeft))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    g_pad[targetIndexForAction(static_cast<int>(Action::NavRight))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    g_pad[targetIndexForAction(static_cast<int>(Action::LaunchGame))][0] =
        make(K::GameControllerButton, SDL_CONTROLLER_BUTTON_START);
    g_actionDown.fill(false);
    g_actionPrev.fill(false);
}

void Controller::initInput() {
    resetDefaults();
    loadConfig();
    int loaded = -1;
    if (char* base = SDL_GetBasePath()) {
        const std::string path = std::string(base) + "gamecontrollerdb.txt";
        SDL_free(base); loaded = SDL_GameControllerAddMappingsFromFile(path.c_str());
    }
    if (loaded < 0) SDL_GameControllerAddMappingsFromFile("gamecontrollerdb.txt");
    for (int i = 0; i < SDL_NumJoysticks(); ++i) addDevice(i);
}

bool Controller::handleEvent(const SDL_Event& e) {
    if (g_capture) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
            cancelCapture();
            return true;
        }
        if (g_captureDevice == DeviceKind::Keyboard && e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                cancelCapture(); return true;
            }
            setCaptureBinding(make(BindingKind::Key, static_cast<int>(e.key.keysym.scancode)));
            return true;
        }
        if (g_captureDevice == DeviceKind::Gamepad) {
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                setCaptureBinding(make(BindingKind::GameControllerButton, e.cbutton.button)); return true;
            }
            if (e.type == SDL_JOYBUTTONDOWN) {
                setCaptureBinding(make(BindingKind::JoystickButton, e.jbutton.button)); return true;
            }
            if (e.type == SDL_JOYHATMOTION && e.jhat.value != SDL_HAT_CENTERED) {
                setCaptureBinding(make(BindingKind::JoystickHat, e.jhat.hat, e.jhat.value)); return true;
            }
            if (e.type == SDL_CONTROLLERAXISMOTION && (e.caxis.value > 18000 || e.caxis.value < -18000)) {
                setCaptureBinding(make(BindingKind::GameControllerAxis, e.caxis.axis, e.caxis.value > 0 ? 1 : -1)); return true;
            }
            if (e.type == SDL_JOYAXISMOTION && (e.jaxis.value > 18000 || e.jaxis.value < -18000)) {
                setCaptureBinding(make(BindingKind::JoystickAxis, e.jaxis.axis, e.jaxis.value > 0 ? 1 : -1)); return true;
            }
        }
    }
    switch (e.type) {
    case SDL_CONTROLLERDEVICEADDED: addDevice(e.cdevice.which); return true;
    case SDL_JOYDEVICEADDED: addDevice(e.jdevice.which); return true;
    case SDL_CONTROLLERDEVICEREMOVED: removeDevice(e.cdevice.which); return true;
    case SDL_JOYDEVICEREMOVED: removeDevice(e.jdevice.which); return true;
    default: return false;
    }
}

void Controller::shutdownInput() { for (Device& d : g_devices) closeDevice(d); g_devices.clear(); }
uint8_t Controller::gamepadState() {
    uint8_t state = readGamepads();
    if (targetDown(targetIndexForAction(static_cast<int>(Action::NavUp)))) state |= Up;
    if (targetDown(targetIndexForAction(static_cast<int>(Action::NavDown)))) state |= Down;
    if (targetDown(targetIndexForAction(static_cast<int>(Action::NavLeft)))) state |= Left;
    if (targetDown(targetIndexForAction(static_cast<int>(Action::NavRight)))) state |= Right;
    if (targetDown(targetIndexForAction(static_cast<int>(Action::LaunchGame)))) state |= Start;
    return state;
}
void Controller::setTouchState(uint8_t state) { g_touchState = state; }
uint8_t Controller::lastPolledState() { return g_lastPolled; }
void Controller::updateActions() {
    for (int i = 0; i < kActionCount; ++i) g_actionDown[i] = targetDown(targetIndexForAction(i));
}
void Controller::poll() {
    buttons_ = static_cast<uint8_t>(readKeyboard() | readGamepads() | g_touchState);
    g_lastPolled = buttons_;
    updateActions();
    if (strobe_) shift_ = buttons_;
}
bool Controller::actionDown(Action a) { const int i = static_cast<int>(a); return i >= 0 && i < kActionCount && g_actionDown[i]; }
bool Controller::actionPressed(Action a) {
    const int i = static_cast<int>(a); if (i < 0 || i >= kActionCount) return false;
    const bool now = g_actionDown[i]; const bool pressed = now && !g_actionPrev[i]; g_actionPrev[i] = now; return pressed;
}

bool Controller::loadConfig() {
    try {
        FILE* f = std::fopen(configPath().c_str(), "rb");
        if (!f) return false;
        std::fclose(f);
        std::ifstream in(configPath());
        json root; in >> root;
        if (!root.is_object()) return false;
        if (root.contains("keyboard") && root["keyboard"].is_array()) {
            const auto& a = root["keyboard"];
            for (int i = 0; i < kDendyCount && i < static_cast<int>(a.size()); ++i) {
                const int sc = a[i].get<int>(); if (sc > SDL_SCANCODE_UNKNOWN && sc < SDL_NUM_SCANCODES) g_keys[i] = static_cast<SDL_Scancode>(sc);
            }
        }
        if (root.contains("gamepad") && root["gamepad"].is_array()) {
            const auto& a = root["gamepad"];
            for (int t = 0; t < kTargetCount && t < static_cast<int>(a.size()); ++t) {
                if (!a[t].is_array()) continue;
                for (int s = 0; s < 2 && s < static_cast<int>(a[t].size()); ++s) g_pad[t][s] = readBinding(a[t][s]);
            }
        }
        if (root.contains("deadZone") && root["deadZone"].is_number_integer()) {
            g_deadZone = std::max(1000, std::min(20000, root["deadZone"].get<int>()));
        }
        return true;
    } catch (...) { resetDefaults(); return false; }
}

bool Controller::saveConfig() {
    try {
        json root; root["version"] = 1; root["deadZone"] = g_deadZone; root["keyboard"] = json::array(); root["gamepad"] = json::array();
        for (SDL_Scancode sc : g_keys) root["keyboard"].push_back(static_cast<int>(sc));
        for (const auto& target : g_pad) {
            json a = json::array(); for (const Binding& b : target) { json item; saveBinding(item, b); a.push_back(item); }
            root["gamepad"].push_back(a);
        }
        const std::string path = configPath(); const std::string temp = path + ".tmp";
        { std::ofstream out(temp, std::ios::binary | std::ios::trunc); if (!out) return false; out << root.dump(2); if (!out) return false; }
        std::remove(path.c_str()); return std::rename(temp.c_str(), path.c_str()) == 0;
    } catch (...) { return false; }
}

const Controller::Binding& Controller::keyboardBinding(int i) {
    static Binding none; static Binding result;
    result = Binding{}; if (i < 0 || i >= kDendyCount) return none;
    result.kind = BindingKind::Key; result.index = static_cast<int>(g_keys[i]); return result;
}
Controller::Binding Controller::gamepadBinding(int target, int slot) {
    if (target < 0 || target >= kTargetCount || slot < 0 || slot >= 2) return Binding{};
    return g_pad[target][slot];
}
bool Controller::setKeyboardBinding(int i, const Binding& b, std::string& error) {
    if (i < 0 || i >= kDendyCount || b.kind != BindingKind::Key || b.index <= SDL_SCANCODE_UNKNOWN || b.index >= SDL_NUM_SCANCODES) { error = "Недопустимая клавиша"; return false; }
    if (bindingConflict(b, i, 0, true)) { error = "Эта клавиша уже назначена другой кнопке"; return false; }
    g_keys[i] = static_cast<SDL_Scancode>(b.index); return true;
}
bool Controller::setGamepadBinding(int target, int slot, const Binding& b, std::string& error) {
    if (target < 0 || target >= kTargetCount || slot < 0 || slot >= 2) { error = "Недопустимое действие"; return false; }
    if (bindingConflict(b, target, slot, false)) { error = "Это нажатие уже назначено другому действию"; return false; }
    g_pad[target][slot] = b; return true;
}
void Controller::beginCapture(DeviceKind device, int target, int slot) {
    g_capture = true; g_captureDevice = device; g_captureTarget = target; g_captureSlot = slot;
    g_captureStatus = device == DeviceKind::Keyboard ? "Нажмите клавишу. Esc — отмена." : "Нажмите кнопку, крестовину или отклоните стик. Esc — отмена.";
}
void Controller::cancelCapture() { g_capture = false; g_captureTarget = -1; g_captureStatus = "Назначение отменено"; }
bool Controller::captureActive() { return g_capture; }
int Controller::captureTarget() { return g_captureTarget; }
int Controller::captureSlot() { return g_captureSlot; }
Controller::DeviceKind Controller::captureDevice() { return g_captureDevice; }
std::string Controller::captureStatus() { return g_captureStatus; }
std::string Controller::bindingName(const Binding& b) {
    if (b.kind == BindingKind::None) return "Не назначено";
    if (b.kind == BindingKind::Key) return SDL_GetScancodeName(static_cast<SDL_Scancode>(b.index));
    if (b.kind == BindingKind::GameControllerButton) {
        static const char* names[SDL_CONTROLLER_BUTTON_MAX] = {
            "A", "B", "X", "Y", "Back", "Guide", "Start", "L-stick",
            "R-stick", "L1", "R1", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right",
            "Доп. кнопка", "Педаль 1", "Педаль 2", "Педаль 3", "Педаль 4", "Сенсорная панель"
        };
        if (b.index >= 0 && b.index < SDL_CONTROLLER_BUTTON_MAX) return names[b.index];
        return std::string("Кнопка ") + std::to_string(b.index);
    }
    if (b.kind == BindingKind::GameControllerAxis) {
        static const char* names[SDL_CONTROLLER_AXIS_MAX] = { "Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "L2", "R2" };
        const char* axisName = (b.index >= 0 && b.index < SDL_CONTROLLER_AXIS_MAX) ? names[b.index] : "Ось";
        return std::string(axisName) + (b.direction > 0 ? " +" : " -");
    }
    if (b.kind == BindingKind::JoystickButton) return std::string("Кнопка ") + std::to_string(b.index + 1);
    if (b.kind == BindingKind::JoystickHat) {
        std::string direction;
        if (b.direction & SDL_HAT_UP) direction += "Up";
        if (b.direction & SDL_HAT_DOWN) direction += "Down";
        if (b.direction & SDL_HAT_LEFT) direction += "Left";
        if (b.direction & SDL_HAT_RIGHT) direction += "Right";
        return std::string("D-pad ") + (direction.empty() ? "—" : direction);
    }
    if (b.kind == BindingKind::JoystickAxis) return std::string("Стик: ось ") + std::to_string(b.index + 1) + (b.direction > 0 ? " +" : " -");
    return "Не назначено";
}
const char* Controller::buttonName(int i) {
    static const char* names[kDendyCount] = { "Вверх", "Вниз", "Влево", "Вправо", "A", "B", "Start", "Select" };
    return i >= 0 && i < kDendyCount ? names[i] : "?";
}
const char* Controller::actionName(int i) {
    static const char* names[kActionCount] = { "В библиотеку", "Сброс игры", "Навигация вверх", "Навигация вниз", "Навигация влево", "Навигация вправо", "Запуск игры" };
    return i >= 0 && i < kActionCount ? names[i] : "?";
}
int Controller::targetCount() { return kTargetCount; }
int Controller::deadZone() { return g_deadZone; }
void Controller::setDeadZone(int value) { g_deadZone = std::max(1000, std::min(20000, value)); }
int Controller::connectedGamepadCount() { return SDL_NumJoysticks(); }
std::string Controller::connectedGamepadName(int index) {
    if (index < 0 || index >= SDL_NumJoysticks()) return {};
    const char* name = SDL_JoystickNameForIndex(index);
    return name ? std::string(name) : std::string("Неизвестное устройство");
}
bool Controller::connectedGamepadIsMapped(int index) {
    return index >= 0 && index < SDL_NumJoysticks() && SDL_IsGameController(index) == SDL_TRUE;
}
void Controller::write(uint8_t value) { strobe_ = (value & 1) != 0; if (strobe_) shift_ = buttons_; }
uint8_t Controller::read() { if (strobe_) shift_ = buttons_; const uint8_t bit = shift_ & 1; shift_ = static_cast<uint8_t>((shift_ >> 1) | 0x80); return bit; }
