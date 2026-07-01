#include "Input.h"

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "xinput.lib")

namespace EwanEngine {
    Input* Input::GetInstance() {
        static Input instance;
        return &instance;
    }

    void Input::Initialize(HINSTANCE hInstance, HWND hwnd) {
        DirectInput8Create(hInstance, DIRECTINPUT_VERSION, IID_IDirectInput8, (void**)directInput.GetAddressOf(), nullptr);
        directInput->CreateDevice(GUID_SysKeyboard, keyboard.GetAddressOf(), nullptr);
        keyboard->SetDataFormat(&c_dfDIKeyboard);
        keyboard->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);

        // マウスの初期化 (追加)
        directInput->CreateDevice(GUID_SysMouse, mouse.GetAddressOf(), nullptr);
        mouse->SetDataFormat(&c_dfDIMouse);
        mouse->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);

        // ジョイスティック（パッド）の初期化
        SetupJoysticks();
    }

    void Input::Update() {
        // 前のフレームの情報をコピー
        memcpy(keyPre, key, sizeof(key));

        // 最新の状態を取得
        keyboard->Acquire();
        keyboard->GetDeviceState(sizeof(key), key);

        // マウス更新 (追加)
        mouseStatePre = mouseState;
        mouse->Acquire();
        mouse->GetDeviceState(sizeof(DIMOUSESTATE), &mouseState);

        // ジョイスティックの更新
        for (auto& joystick : joysticks) {
            joystick.statePre_ = joystick.state_;

            if (joystick.type_ == PadType::XInput) {
                XINPUT_STATE state{};
                if (XInputGetState(joystick.port_, &state) == ERROR_SUCCESS) {
                    // デッドゾーンの適用
                    if (std::abs(state.Gamepad.sThumbLX) < joystick.deadZoneL_ && std::abs(state.Gamepad.sThumbLY) < joystick.deadZoneL_) {
                        state.Gamepad.sThumbLX = 0;
                        state.Gamepad.sThumbLY = 0;
                    }
                    if (std::abs(state.Gamepad.sThumbRX) < joystick.deadZoneR_ && std::abs(state.Gamepad.sThumbRY) < joystick.deadZoneR_) {
                        state.Gamepad.sThumbRX = 0;
                        state.Gamepad.sThumbRY = 0;
                    }
                    joystick.state_.xInput_ = state;
                } else {
                    // 接続が切れた場合はリセット
                    ZeroMemory(&joystick.state_.xInput_, sizeof(XINPUT_STATE));
                }
            } else if (joystick.type_ == PadType::DirectInput) {
                joystick.device_->Poll();
                HRESULT hr = joystick.device_->Acquire();
                if (SUCCEEDED(hr)) {
                    joystick.device_->GetDeviceState(sizeof(DIJOYSTATE2), &joystick.state_.directInput_);
                }
            }
        }
    }

    bool Input::PushKey(BYTE dikCode) {
        return key[dikCode] & 0x80;
    }

    bool Input::TriggerKey(BYTE dikCode) {
        return (key[dikCode] & 0x80) && !(keyPre[dikCode] & 0x80);
    }

    bool Input::ReleaseKey(BYTE dikCode) {
        return !(key[dikCode] & 0x80) && (keyPre[dikCode] & 0x80);
    }

    bool Input::PushMouseButton(int buttonNumber) const {
        return mouseState.rgbButtons[buttonNumber] & 0x80;
    }

    bool Input::GetJoystickState(int32_t stickNo, DIJOYSTATE2& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::DirectInput) return false;
        out = joysticks[stickNo].state_.directInput_;
        return true;
    }

    bool Input::GetJoystickStatePrevious(int32_t stickNo, DIJOYSTATE2& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::DirectInput) return false;
        out = joysticks[stickNo].statePre_.directInput_;
        return true;
    }

    bool Input::GetJoystickState(int32_t stickNo, XINPUT_STATE& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::XInput) return false;
        out = joysticks[stickNo].state_.xInput_;
        return true;
    }

    bool Input::GetJoystickStatePrevious(int32_t stickNo, XINPUT_STATE& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::XInput) return false;
        out = joysticks[stickNo].statePre_.xInput_;
        return true;
    }

    void Input::SetJoystickDeadZone(int32_t stickNo, int32_t deadZoneL, int32_t deadZoneR) {
        if (stickNo < 0 || stickNo >= joysticks.size()) return;
        joysticks[stickNo].deadZoneL_ = deadZoneL;
        joysticks[stickNo].deadZoneR_ = deadZoneR;
    }

    size_t Input::GetNumberOfJoysticks() const {
        return joysticks.size();
    }

    void Input::SetupJoysticks() {
        joysticks.clear();

        // XInputの接続チェック
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE state;
            ZeroMemory(&state, sizeof(XINPUT_STATE));
            if (XInputGetState(i, &state) == ERROR_SUCCESS) {
                Joystick joy{};
                joy.type_ = PadType::XInput;
                joy.port_ = i; // XInputポートを記憶
                joy.deadZoneL_ = XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE;
                joy.deadZoneR_ = XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
                joy.state_.xInput_ = state;
                joy.statePre_.xInput_ = state;
                joysticks.push_back(joy);
            }
        }

        // DirectInputの接続チェック (XInputで検出されなかったものを補完)
        directInput->EnumDevices(DI8DEVCLASS_GAMECTRL, EnumJoysticksCallback, this, DIEDFL_ATTACHEDONLY);
    }

    BOOL CALLBACK Input::EnumJoysticksCallback(const DIDEVICEINSTANCE* pdidInstance, VOID* pContext) noexcept {
        Input* input = static_cast<Input*>(pContext);

        Microsoft::WRL::ComPtr<IDirectInputDevice8> joystick;
        HRESULT hr = input->directInput->CreateDevice(pdidInstance->guidInstance, &joystick, nullptr);
        if (FAILED(hr)) return DIENUM_CONTINUE;

        hr = joystick->SetDataFormat(&c_dfDIJoystick2);
        if (FAILED(hr)) return DIENUM_CONTINUE;

        hr = joystick->SetCooperativeLevel(input->hwnd_, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
        if (FAILED(hr)) return DIENUM_CONTINUE;

        Joystick joy{};
        joy.type_ = PadType::DirectInput;
        joy.device_ = joystick;
        joy.deadZoneL_ = 0;
        joy.deadZoneR_ = 0;
        joy.port_ = -1; // DirectInputの場合は不使用
        joy.device_->Acquire();
        joy.device_->GetDeviceState(sizeof(DIJOYSTATE2), &joy.state_.directInput_);
        joy.statePre_ = joy.state_;

        input->joysticks.push_back(joy);

        return DIENUM_CONTINUE;
    }
}