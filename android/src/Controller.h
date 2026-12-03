#pragma once
#include <cstdint>
#include <string>
#include <SDL.h>

class Controller {
public:
    enum Button : uint8_t {
        A = 0x01, B = 0x02, Select = 0x04, Start = 0x08,
        Up = 0x10, Down = 0x20, Left = 0x40, Right = 0x80
    };

    enum class Action : int {
        BackToLibrary = 0,
        ResetGame,
        NavUp,
        NavDown,
        NavLeft,
        NavRight,
        LaunchGame,
        Count
    };

    enum class DeviceKind : int { Keyboard = 0, Gamepad = 1 };
    enum class BindingKind : int {
        None = 0, Key, GameControllerButton, GameControllerAxis,
        JoystickButton, JoystickHat, JoystickAxis
    };

    struct Binding {
        BindingKind kind = BindingKind::None;
        int index = -1;
        int direction = 0;
        bool operator==(const Binding& other) const {
            return kind == other.kind && index == other.index && direction == other.direction;
        }
    };

    static void initInput();
    static bool handleEvent(const SDL_Event& e);
    static void shutdownInput();

    static uint8_t gamepadState();
    static void updateActions();
    // Состояние экранного геймпада (Android/сенсор): маска Button, добавляется к клавиатуре и геймпадам
    static void setTouchState(uint8_t state);
    static uint8_t lastPolledState(); // что прочитал эмулятор при последнем poll() (для отладки)
    void poll();

    static bool actionDown(Action action);
    static bool actionPressed(Action action);

    static bool loadConfig();
    static bool saveConfig();
    static void resetDefaults();
    static const Binding& keyboardBinding(int buttonIndex);
    static Binding gamepadBinding(int targetIndex, int slot = 0);
    static bool setKeyboardBinding(int buttonIndex, const Binding& binding, std::string& error);
    static bool setGamepadBinding(int targetIndex, int slot, const Binding& binding, std::string& error);
    static void beginCapture(DeviceKind device, int targetIndex, int slot = 0);
    static void cancelCapture();
    static bool captureActive();
    static int captureTarget();
    static int captureSlot();
    static DeviceKind captureDevice();
    static std::string captureStatus();
    static std::string bindingName(const Binding& binding);
    static const char* buttonName(int index);
    static const char* actionName(int index);
    static int targetCount();
    static int deadZone();
    static void setDeadZone(int value);
    static int connectedGamepadCount();
    static std::string connectedGamepadName(int index);
    static bool connectedGamepadIsMapped(int index);

    void write(uint8_t value);
    uint8_t read();
    uint8_t state() const { return buttons_; }

private:
    uint8_t buttons_ = 0;
    uint8_t shift_ = 0;
    bool strobe_ = false;
};
