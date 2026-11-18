#include "InputMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <unordered_map>

#include "externals/nlohmann/json.hpp"

#include "Base/Logger.h"
#include "Input/Input.h"

using nlohmann::json;
using MyMath::Vector2;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== JSON の名前と読む物の表 =====
		/// <summary>JSON に書く名前 → 読む物。**ここに足せば JSON に書けるようになります**</summary>
		const std::unordered_map<std::string, InputControl>& ControlTable() {
			static const std::unordered_map<std::string, InputControl> table = [] {
				using K = InputControl::Kind;
				std::unordered_map<std::string, InputControl> t;
				// --- 文字と数字のキー ---
				// 大きさは 26 文字 + 10 数字。std::array の pair は外側の {} が要るので二重に括る
				const std::array<std::pair<char, int>, 36> letters = { {
					{'A', DIK_A}, {'B', DIK_B}, {'C', DIK_C}, {'D', DIK_D}, {'E', DIK_E}, {'F', DIK_F}, {'G', DIK_G},
					{'H', DIK_H}, {'I', DIK_I}, {'J', DIK_J}, {'K', DIK_K}, {'L', DIK_L}, {'M', DIK_M}, {'N', DIK_N},
					{'O', DIK_O}, {'P', DIK_P}, {'Q', DIK_Q}, {'R', DIK_R}, {'S', DIK_S}, {'T', DIK_T}, {'U', DIK_U},
					{'V', DIK_V}, {'W', DIK_W}, {'X', DIK_X}, {'Y', DIK_Y}, {'Z', DIK_Z},
					{'0', DIK_0}, {'1', DIK_1}, {'2', DIK_2}, {'3', DIK_3}, {'4', DIK_4},
					{'5', DIK_5}, {'6', DIK_6}, {'7', DIK_7}, {'8', DIK_8}, {'9', DIK_9},
				} };
				for (const auto& [c, dik] : letters) {
					t[std::string("Key.") + c] = { K::Key, dik };
				}
				// --- 名前のあるキー ---
				const std::array<std::pair<const char*, int>, 27> keys = { {
					{"Key.Space", DIK_SPACE}, {"Key.Enter", DIK_RETURN}, {"Key.Escape", DIK_ESCAPE}, {"Key.Tab", DIK_TAB},
					{"Key.Backspace", DIK_BACK},
					{"Key.LeftShift", DIK_LSHIFT}, {"Key.RightShift", DIK_RSHIFT},
					{"Key.LeftCtrl", DIK_LCONTROL}, {"Key.RightCtrl", DIK_RCONTROL},
					{"Key.LeftAlt", DIK_LMENU}, {"Key.RightAlt", DIK_RMENU},
					{"Key.Up", DIK_UP}, {"Key.Down", DIK_DOWN}, {"Key.Left", DIK_LEFT}, {"Key.Right", DIK_RIGHT},
					{"Key.F1", DIK_F1}, {"Key.F2", DIK_F2}, {"Key.F3", DIK_F3}, {"Key.F4", DIK_F4},
					{"Key.F5", DIK_F5}, {"Key.F6", DIK_F6}, {"Key.F7", DIK_F7}, {"Key.F8", DIK_F8},
					{"Key.F9", DIK_F9}, {"Key.F10", DIK_F10}, {"Key.F11", DIK_F11}, {"Key.F12", DIK_F12},
				} };
				for (const auto& [name, dik] : keys) {
					t[name] = { K::Key, dik };
				}
				// --- パッドのボタン ---
				const std::array<std::pair<const char*, int>, 14> pad = { {
					{"Pad.A", XINPUT_GAMEPAD_A}, {"Pad.B", XINPUT_GAMEPAD_B}, {"Pad.X", XINPUT_GAMEPAD_X}, {"Pad.Y", XINPUT_GAMEPAD_Y},
					{"Pad.LB", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"Pad.RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
					{"Pad.Back", XINPUT_GAMEPAD_BACK}, {"Pad.Start", XINPUT_GAMEPAD_START},
					{"Pad.LS", XINPUT_GAMEPAD_LEFT_THUMB}, {"Pad.RS", XINPUT_GAMEPAD_RIGHT_THUMB},
					{"Pad.DPadUp", XINPUT_GAMEPAD_DPAD_UP}, {"Pad.DPadDown", XINPUT_GAMEPAD_DPAD_DOWN},
					{"Pad.DPadLeft", XINPUT_GAMEPAD_DPAD_LEFT}, {"Pad.DPadRight", XINPUT_GAMEPAD_DPAD_RIGHT},
				} };
				for (const auto& [name, bit] : pad) {
					t[name] = { K::PadButton, bit };
				}
				// --- トリガーとスティック（code は 0 が左、1 が右） ---
				t["Pad.LT"] = { K::PadTrigger, 0 };
				t["Pad.RT"] = { K::PadTrigger, 1 };
				t["Pad.LeftStick"] = { K::PadStick, 0 };
				t["Pad.RightStick"] = { K::PadStick, 1 };
				return t;
			}();
			return table;
		}

		// ===== JSON の名前を読む物に直す =====
		InputControl ParseControl(const json& j, const std::string& actionName) {
			if (!j.is_string()) { return {}; }
			const std::string name = j.get<std::string>();
			auto it = ControlTable().find(name);
			if (it == ControlTable().end()) {
				ReportProblem("[Input] unknown control: " + name + " (action " + actionName + ")\n");
				return {};
			}
			return it->second;
		}

		// ===== パッドの状態を取る =====
		/// <summary>パッドの今の状態。つながっていなければ false</summary>
		bool GetPad(int padIndex, XINPUT_STATE& state) {
			return Input::GetInstance()->GetJoystickState(padIndex, state);
		}

		// ===== スティックの値を丸める =====
		/// <summary>スティックの値を -1〜1 に。デッドゾーンの内側は 0、外側は 0〜1 に引き伸ばす</summary>
		Vector2 NormalizeStick(SHORT x, SHORT y, SHORT deadZone) {
			const float fx = static_cast<float>(x);
			const float fy = static_cast<float>(y);
			const float length = std::sqrt(fx * fx + fy * fy);
			if (length <= deadZone) { return { 0.0f, 0.0f }; }
			// (std::min) と括るのは Windows.h の min マクロに化けないように
			const float scaled = (std::min)((length - deadZone) / (32767.0f - deadZone), 1.0f);
			return { fx / length * scaled, fy / length * scaled };
		}

		// ===== 読む物1つをボタンとして読む =====
		/// <summary>ボタンとして読む（トリガーは半分より押し込んだら）</summary>
		bool ReadControlDown(const InputControl& control, int padIndex) {
			using K = InputControl::Kind;
			switch (control.kind) {
			case K::Key:
				return Input::GetInstance()->PushKey(static_cast<BYTE>(control.code));
			case K::PadButton: {
				XINPUT_STATE s{};
				return GetPad(padIndex, s) && (s.Gamepad.wButtons & control.code) != 0;
			}
			case K::PadTrigger: {
				XINPUT_STATE s{};
				if (!GetPad(padIndex, s)) { return false; }
				const BYTE value = control.code == 0 ? s.Gamepad.bLeftTrigger : s.Gamepad.bRightTrigger;
				return value >= 128;
			}
			case K::PadStick: {
				XINPUT_STATE s{};
				if (!GetPad(padIndex, s)) { return false; }
				const Vector2 v = control.code == 0
					? NormalizeStick(s.Gamepad.sThumbLX, s.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
					: NormalizeStick(s.Gamepad.sThumbRX, s.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
				return v.x * v.x + v.y * v.y >= 0.25f;
			}
			default:
				return false;
			}
		}
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== JSON から割り当ての表を読む =====
	std::shared_ptr<InputMap> InputMap::Load(const std::string& path) {
		// --- ファイルを読む ---
		std::ifstream file(path);
		if (!file.is_open()) {
			ReportProblem("[Input] map not found: " + path + "\n");
			return nullptr;
		}
		const json root = json::parse(file, nullptr, false);
		if (root.is_discarded() || !root.is_object()) {
			ReportProblem("[Input] map is not valid JSON: " + path + "\n");
			return nullptr;
		}

		auto map = std::make_shared<InputMap>();
		// value() はコピーを返すので、範囲 for の前に変数で受ける（SceneSerializer と同じ注意）
		const json actions = root.value("actions", json::object());
		if (!actions.is_object()) { return map; }

		// --- 操作ごとに定義を作る ---
		for (const auto& [name, a] : actions.items()) {
			if (!a.is_object()) { continue; }
			InputActionDef def;
			def.name = name;
			def.type = a.value("type", std::string("button")) == "axis2" ? InputActionType::Axis2 : InputActionType::Button;
			def.doubleTapSeconds = a.value("doubleTapSeconds", 0.0f);
			// 前はフレーム数で "doubleTap" と書いていた。黙って無視すると猶予が無くなるので知らせる
			if (a.contains("doubleTap")) {
				ReportProblem("[Input] " + path + ": \"doubleTap\" (frames) is now \"doubleTapSeconds\" (seconds) in action " + name + "\n");
			}

			// --- 割り当てを読む ---
			const json bindings = a.value("bindings", json::array());
			for (const json& b : bindings) {
				InputBinding binding;
				if (b.is_object()) {
					// 上下左右の4つで1本の2軸を作る（WASD や十字キー）
					binding.isComposite = true;
					if (b.contains("up")) { binding.up = ParseControl(b["up"], name); }
					if (b.contains("down")) { binding.down = ParseControl(b["down"], name); }
					if (b.contains("left")) { binding.left = ParseControl(b["left"], name); }
					if (b.contains("right")) { binding.right = ParseControl(b["right"], name); }
				} else {
					binding.control = ParseControl(b, name);
					if (!binding.control.IsValid()) { continue; }
				}
				def.bindings.push_back(binding);
			}
			map->actions_.push_back(std::move(def));
		}
		return map;
	}

	// ===== 操作の番号を名前で引く =====
	int InputMap::FindIndex(const std::string& name) const {
		for (size_t i = 0; i < actions_.size(); ++i) {
			if (actions_[i].name == name) { return static_cast<int>(i); }
		}
		return -1;
	}

	//=============================================================================
	// デバイスから読む
	//=============================================================================


	// ===== 割り当て1つをボタンとして読む =====
	bool ReadButton(const InputBinding& binding, int padIndex) {
		if (binding.isComposite) {
			return ReadControlDown(binding.up, padIndex) || ReadControlDown(binding.down, padIndex)
				|| ReadControlDown(binding.left, padIndex) || ReadControlDown(binding.right, padIndex);
		}
		return ReadControlDown(binding.control, padIndex);
	}

	// ===== 割り当て1つを2軸として読む =====
	Vector2 ReadAxis2(const InputBinding& binding, int padIndex) {
		Vector2 v = { 0.0f, 0.0f };
		if (binding.isComposite) {
			if (ReadControlDown(binding.up, padIndex)) { v.y += 1.0f; }
			if (ReadControlDown(binding.down, padIndex)) { v.y -= 1.0f; }
			if (ReadControlDown(binding.right, padIndex)) { v.x += 1.0f; }
			if (ReadControlDown(binding.left, padIndex)) { v.x -= 1.0f; }
		} else if (binding.control.kind == InputControl::Kind::PadStick) {
			XINPUT_STATE s{};
			if (GetPad(padIndex, s)) {
				v = binding.control.code == 0
					? NormalizeStick(s.Gamepad.sThumbLX, s.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
					: NormalizeStick(s.Gamepad.sThumbRX, s.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
			}
		}
		// 斜めで速くならないよう、長さは1まで
		const float length = std::sqrt(v.x * v.x + v.y * v.y);
		if (length > 1.0f) { v = { v.x / length, v.y / length }; }
		return v;
	}
}
