#pragma once
#include <windows.h>
#include <array>
#include <vector>
#include <wrl.h>
#include <XInput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

namespace EwanEngine {
	class Input {
	public:

		enum class PadType {
			DirectInput,
			XInput,
		};

		union State {
			XINPUT_STATE xInput_;
			DIJOYSTATE2 directInput_;
		};

		struct Joystick {
			Microsoft::WRL::ComPtr<IDirectInputDevice8> device_;
			int32_t deadZoneL_;
			int32_t deadZoneR_;
			PadType type_;
			State state_;
			State statePre_;
			int32_t port_; // XInput用ポート番号
		};

		// シングルトンインスタンスの取得
		static Input* GetInstance();

		void Initialize(HINSTANCE hInstance, HWND hwnd);
		void Update();

		// キーの状態判定
		bool PushKey(BYTE dikCode);    // 押しっぱなし
		bool TriggerKey(BYTE dikCode); // 押した瞬間
		bool ReleaseKey(BYTE dikCode); // 離した瞬間

		// --- マウス ---
		// マウスの移動量を取得 (x, y, wheel)
		DIMOUSESTATE GetMouseMove() const { return mouseState; }
		// ボタンの状態 (0:左, 1:右, 2:中)
		bool PushMouseButton(int buttonNumber) const;

		// --- ジョイスティック（パッド） ---
		// 現在のジョイスティック状態を取得する(DirectInput)
		bool GetJoystickState(int32_t stickNo, DIJOYSTATE2& out) const;
		// 前回のジョイスティック状態を取得する(DirectInput)
		bool GetJoystickStatePrevious(int32_t stickNo, DIJOYSTATE2& out) const;

		// 現在のジョイスティック状態を取得する(XInput)
		bool GetJoystickState(int32_t stickNo, XINPUT_STATE& out) const;
		// 前回のジョイスティック状態を取得する(XInput)
		bool GetJoystickStatePrevious(int32_t stickNo, XINPUT_STATE& out) const;

		// デッドゾーンを設定する
		void SetJoystickDeadZone(int32_t stickNo, int32_t deadZoneL, int32_t deadZoneR);
		// 接続されているジョイスティック数を取得する
		size_t GetNumberOfJoysticks() const;

	private:
		Input() = default;
		~Input() = default;
		Input(const Input&) = delete;
		Input& operator=(const Input&) = delete;

		// ジョイスティックのセットアップ
		void SetupJoysticks();
		static BOOL CALLBACK EnumJoysticksCallback(const DIDEVICEINSTANCE* pdidInstance, VOID* pContext) noexcept;

		Microsoft::WRL::ComPtr<IDirectInput8> directInput;
		Microsoft::WRL::ComPtr<IDirectInputDevice8> keyboard;
		Microsoft::WRL::ComPtr<IDirectInputDevice8> mouse;

		// 接続されている全ジョイスティック
		std::vector<Joystick> joysticks;

		BYTE key[256] = {};
		BYTE keyPre[256] = {};

		// マウス状態
		DIMOUSESTATE mouseState = {};
		DIMOUSESTATE mouseStatePre = {};

		HWND hwnd_ = nullptr;
	};
}

