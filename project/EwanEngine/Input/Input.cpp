#include "Input.h"

#include <cmath> // std::abs 用

// 必要な静的ライブラリのリンク
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "xinput.lib")

namespace EwanEngine {

    //=============================================================================
    // 初期化・更新
    //=============================================================================


    // ===== インスタンスの取得 =====
    Input* Input::GetInstance() {
        static Input instance;
        return &instance;
    }

    // ===== 初期化 =====
    void Input::Initialize(HINSTANCE hInstance, HWND hwnd) {
        // ウィンドウハンドルを保存（DirectInputのコールバック関数等で使用するため）
        hwnd_ = hwnd;

        // 1. DirectInputオブジェクトの生成
        DirectInput8Create(hInstance, DIRECTINPUT_VERSION, IID_IDirectInput8, (void**)directInput.GetAddressOf(), nullptr);

        // 2. キーボードデバイスの初期化と設定
        directInput->CreateDevice(GUID_SysKeyboard, keyboard.GetAddressOf(), nullptr);
        keyboard->SetDataFormat(&c_dfDIKeyboard); // データフォーマットの指定
        // 協調レベルの設定：フォアグラウンド（アクティブ時のみ受付）かつノンエクスクルーシブ（他のアプリと共有）
        keyboard->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);

        // 3. マウスデバイスの初期化と設定
        directInput->CreateDevice(GUID_SysMouse, mouse.GetAddressOf(), nullptr);
        mouse->SetDataFormat(&c_dfDIMouse);
        mouse->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);

        // 4. ジョイスティック（ゲームパッド）の初期検出とセットアップ
        SetupJoysticks();
    }

    // ===== 毎フレーム、全部の機器の状態を読む =====
    void Input::Update() {
        // --- キーボードの更新 ---
        // 前フレームのキー情報を退避
        keyPre = key;
        // 入力制御権の取得（フォーカス外れ対策）
        keyboard->Acquire();
        // 最新の状態を読み込み
        if (FAILED(keyboard->GetDeviceState(static_cast<DWORD>(key.size()), key.data()))) {
            // ウィンドウが前面に無いあいだは読めない。**押されていない扱いにする**
            // （前の値を残すと、戻ってきたときに離した判定が出ます）
            key.fill(0);
            isKeyboardLost_ = true;
        } else if (isKeyboardLost_) {
            // 取り戻した最初のフレーム。**押しっぱなしを「押した瞬間」にしない。**
            // これが無いと、他のウィンドウから戻った瞬間に
            // 「なにか押してください」が反応して勝手に進みます
            keyPre = key;
            isKeyboardLost_ = false;
        }

        // --- マウスの更新 ---
        // 前フレームのマウス情報を退避
        mouseStatePre = mouseState;
        mouse->Acquire();
        // 最新の状態を読み込み（取得失敗時は入力値をリセットして安全性を確保）
        if (FAILED(mouse->GetDeviceState(sizeof(DIMOUSESTATE), &mouseState))) {
            ZeroMemory(&mouseState, sizeof(DIMOUSESTATE));
        }

        // --- ジョイスティック（パッド）の更新 ---
        for (auto& joystick : joysticks) {
            // 前フレームのパッド情報を退避
            joystick.statePre_ = joystick.state_;

            // XInput対応のパッドの場合
            if (joystick.type_ == PadType::XInput) {
                XINPUT_STATE state{};
                // 接続されているポートから状態を取得
                if (XInputGetState(joystick.port_, &state) == ERROR_SUCCESS) {

                    // 左スティックのデッドゾーン（遊び）処理
                    if (std::abs(state.Gamepad.sThumbLX) < joystick.deadZoneL_ &&
                        std::abs(state.Gamepad.sThumbLY) < joystick.deadZoneL_) {
                        state.Gamepad.sThumbLX = 0;
                        state.Gamepad.sThumbLY = 0;
                    }

                    // 右スティックのデッドゾーン（遊び）処理
                    if (std::abs(state.Gamepad.sThumbRX) < joystick.deadZoneR_ &&
                        std::abs(state.Gamepad.sThumbRY) < joystick.deadZoneR_) {
                        state.Gamepad.sThumbRX = 0;
                        state.Gamepad.sThumbRY = 0;
                    }

                    joystick.state_.xInput_ = state;
                } else {
                    // 途中で接続が切れた場合は安全のためにデータをクリア
                    ZeroMemory(&joystick.state_.xInput_, sizeof(XINPUT_STATE));
                }
            }
            // DirectInput対応のパッドの場合
            else if (joystick.type_ == PadType::DirectInput) {
                // デバイスの状態を強制更新
                joystick.device_->Poll();
                // 制御権の確保と状態取得
                HRESULT hr = joystick.device_->Acquire();
                if (SUCCEEDED(hr)) {
                    joystick.device_->GetDeviceState(sizeof(DIJOYSTATE2), &joystick.state_.directInput_);
                }
            }
        }
    }

    //=============================================================================
    // キーボードの入力状態判定
    //=============================================================================


    // ===== キーが押されているか =====
    bool Input::PushKey(BYTE dikCode) {
        // 最上位ビットが1(0x80)なら「押されている」
        return key[dikCode] & 0x80;
    }

    // ===== キーが押された瞬間か =====
    bool Input::TriggerKey(BYTE dikCode) {
        // 現在押されていて、かつ前フレームで押されていなければ「押された瞬間」
        return (key[dikCode] & 0x80) && !(keyPre[dikCode] & 0x80);
    }

    // ===== どれかのキーが押された瞬間か =====
    bool Input::IsAnyKeyTriggered() const {
        // 256個を毎フレーム舐めるだけ。拾うキーを列挙すると必ず漏れる
        for (size_t i = 0; i < key.size(); ++i) {
            if ((key[i] & 0x80) && !(keyPre[i] & 0x80)) {
                return true;
            }
        }
        return false;
    }

    // ===== パッドのどれかのボタンが押された瞬間か =====
    bool Input::IsAnyGamepadButtonTriggered(int32_t stickNo) const {
        XINPUT_STATE current{};
        XINPUT_STATE previous{};
        if (!GetJoystickState(stickNo, current) || !GetJoystickStatePrevious(stickNo, previous)) {
            return false;
        }

        // 前フレームに立っていなかったビットが立ったか（十字キー・押し込みも含む）
        if ((current.Gamepad.wButtons & ~previous.Gamepad.wButtons) != 0) {
            return true;
        }

        // LT/RTはアナログなので、踏み込んだ瞬間だけ拾う
        auto crossed = [](BYTE now, BYTE before) {
            return now > XINPUT_GAMEPAD_TRIGGER_THRESHOLD
                && before <= XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        };
        return crossed(current.Gamepad.bLeftTrigger, previous.Gamepad.bLeftTrigger)
            || crossed(current.Gamepad.bRightTrigger, previous.Gamepad.bRightTrigger);
    }

    // ===== キーかパッドで何か押された瞬間か =====
    bool Input::IsAnyInputTriggered(int32_t stickNo) const {
        return IsAnyKeyTriggered() || IsAnyGamepadButtonTriggered(stickNo);
    }

    // ===== キーが離された瞬間か =====
    bool Input::ReleaseKey(BYTE dikCode) {
        // 現在押されておらず、かつ前フレームで押されていれば「離された瞬間」
        return !(key[dikCode] & 0x80) && (keyPre[dikCode] & 0x80);
    }

    //=============================================================================
    // マウスの入力状態判定
    //=============================================================================


    // ===== マウスの移動量 =====
    DIMOUSESTATE Input::GetMouseMove() const {
        return mouseState;
    }

    // ===== マウスのボタンが押されているか =====
    bool Input::PushMouseButton(int buttonNumber) const {
        return mouseState.rgbButtons[buttonNumber] & 0x80;
    }

    // ===== マウスのボタンが押された瞬間か =====
    bool Input::TriggerMouseButton(int buttonNumber) const {
        return (mouseState.rgbButtons[buttonNumber] & 0x80) && !(mouseStatePre.rgbButtons[buttonNumber] & 0x80);
    }

    // ===== マウスのボタンが離された瞬間か =====
    bool Input::ReleaseMouseButton(int buttonNumber) const {
        return !(mouseState.rgbButtons[buttonNumber] & 0x80) && (mouseStatePre.rgbButtons[buttonNumber] & 0x80);
    }

    //=============================================================================
    // ジョイスティックの状態取得
    //=============================================================================


    // ===== 今の状態（DirectInput） =====
    bool Input::GetJoystickState(int32_t stickNo, DIJOYSTATE2& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::DirectInput) return false;
        out = joysticks[stickNo].state_.directInput_;
        return true;
    }

    // ===== 前の状態（DirectInput） =====
    bool Input::GetJoystickStatePrevious(int32_t stickNo, DIJOYSTATE2& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::DirectInput) return false;
        out = joysticks[stickNo].statePre_.directInput_;
        return true;
    }

    // ===== 今の状態（XInput） =====
    bool Input::GetJoystickState(int32_t stickNo, XINPUT_STATE& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::XInput) return false;
        out = joysticks[stickNo].state_.xInput_;
        return true;
    }

    // ===== 前の状態（XInput） =====
    bool Input::GetJoystickStatePrevious(int32_t stickNo, XINPUT_STATE& out) const {
        if (stickNo < 0 || stickNo >= joysticks.size()) return false;
        if (joysticks[stickNo].type_ != PadType::XInput) return false;
        out = joysticks[stickNo].statePre_.xInput_;
        return true;
    }

    // ===== スティックの遊びを決める =====
    void Input::SetJoystickDeadZone(int32_t stickNo, int32_t deadZoneL, int32_t deadZoneR) {
        if (stickNo < 0 || stickNo >= joysticks.size()) return;
        joysticks[stickNo].deadZoneL_ = deadZoneL;
        joysticks[stickNo].deadZoneR_ = deadZoneR;
    }

    // ===== つながっているパッドの数 =====
    size_t Input::GetNumberOfJoysticks() const {
        return joysticks.size();
    }

    //=============================================================================
    // ジョイスティックの自動検出処理
    //=============================================================================


    // ===== つながっているパッドを探す =====
    void Input::SetupJoysticks() {
        joysticks.clear();

        // --- XInput のパッド ---
        // 1. まず XInput 規格のゲームパッド（Xboxコントローラーなど）を最大4台まで検出
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE state;
            ZeroMemory(&state, sizeof(XINPUT_STATE));

            // 接続チェックが成功したらリストに追加
            if (XInputGetState(i, &state) == ERROR_SUCCESS) {
                Joystick joy{};
                joy.type_ = PadType::XInput;
                joy.port_ = i;
                // 初期値として標準のデッドゾーン値を設定
                joy.deadZoneL_ = XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE;
                joy.deadZoneR_ = XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
                joy.state_.xInput_ = state;
                joy.statePre_.xInput_ = state;
                joysticks.push_back(joy);
            }
        }

        // --- DirectInput のパッド ---
        // 2. 次に DirectInput 規格のデバイスを検出して補完
        if (directInput) {
            // DI8DEVCLASS_GAMECTRL（ゲームコントローラ型）のデバイスを列挙。検出時に関数を呼び出す
            directInput->EnumDevices(DI8DEVCLASS_GAMECTRL, EnumJoysticksCallback, this, DIEDFL_ATTACHEDONLY);
        }
    }

    // ===== 見つかった DirectInput のパッドを足す =====
    // DirectInputデバイスが見つかるたびにWindowsシステムから自動で呼び出されるコールバック関数
    BOOL CALLBACK Input::EnumJoysticksCallback(const DIDEVICEINSTANCE* pdidInstance, VOID* pContext) noexcept {
        Input* input = static_cast<Input*>(pContext);

        // --- デバイスを作って設定する ---
        // デバイスの生成
        Microsoft::WRL::ComPtr<IDirectInputDevice8> joystick;
        HRESULT hr = input->directInput->CreateDevice(pdidInstance->guidInstance, &joystick, nullptr);
        if (FAILED(hr)) return DIENUM_CONTINUE; // 失敗したら次のデバイスの検出へ

        // ジョイスティック用のデータフォーマットを設定
        hr = joystick->SetDataFormat(&c_dfDIJoystick2);
        if (FAILED(hr)) return DIENUM_CONTINUE;

        // ウィンドウとの協調レベルを設定
        hr = joystick->SetCooperativeLevel(input->hwnd_, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
        if (FAILED(hr)) return DIENUM_CONTINUE;

        // --- 一覧に足す ---
        // 管理用構造体に情報を詰めてベクターへ追加
        Joystick joy{};
        joy.type_ = PadType::DirectInput;
        joy.device_ = joystick;
        joy.deadZoneL_ = 0; // DirectInputは機器ごとに範囲が異なるため初期値は0
        joy.deadZoneR_ = 0;
        joy.port_ = -1;     // DirectInputのため不使用

        // 初回の状態を読み込んでおく
        joy.device_->Acquire();
        joy.device_->GetDeviceState(sizeof(DIJOYSTATE2), &joy.state_.directInput_);
        joy.statePre_ = joy.state_;

        input->joysticks.push_back(joy);

        return DIENUM_CONTINUE; // 次のデバイスがあれば列挙を続ける
    }
}