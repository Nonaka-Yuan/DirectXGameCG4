#include "InputMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <unordered_map>

#include "externals/nlohmann/json.hpp"

#include "Base/Logger.h"
#include "Input/Input.h"

using nlohmann::ordered_json;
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
				// --- マウス（値は PlayerInput が作る。押して決めるでは拾わず、一覧から選ぶ） ---
				t["Mouse.Aim"] = { K::MouseAim, 0 };
				// --- マウスのボタン（押して決めるでは拾わない。札を押すのも左クリックなので、必ず Mouse.Left に決まってしまう） ---
				t["Mouse.Left"] = { K::MouseButton, 0 };
				t["Mouse.Right"] = { K::MouseButton, 1 };
				t["Mouse.Middle"] = { K::MouseButton, 2 };

				return t;
				}();
			return table;
		}

		// ===== 読めない所を知らせる =====
		/// <summary>errors があればそこへ（窓口の命令が断る）、無ければ問題として出す（ファイルを読んだとき）</summary>
		void Complain(const std::string& message, const std::string& where, std::vector<std::string>* errors) {
			if (errors) {
				errors->push_back(message + " (" + where + ")");
				return;
			}
			ReportProblem("[Input] " + where + ": " + message + "\n");
		}

		// ===== JSON の名前を読む物に直す =====
		InputControl ParseControl(const ordered_json& j, const std::string& where, std::vector<std::string>* errors) {
			if (!j.is_string()) {
				Complain("a control must be a name like \"Key.Space\": " + j.dump(), where, errors);
				return {};
			}
			const std::string name = j.get<std::string>();
			const auto it = ControlTable().find(name);
			if (it == ControlTable().end()) {
				Complain("unknown control: " + name, where, errors);
				return {};
			}
			return it->second;
		}

		// ===== 小数をファイルに書く形に丸める =====
		/// <summary>
		/// 有効数字6桁に丸める（float の 0.2 をそのまま書くと 0.20000000298 になり、手で読めないため。
		/// SceneSerializer::RoundFloats と同じ丸め。"{:.6g}" は printf の "%.6g" と同じ形）
		/// </summary>
		double RoundForFile(float value) {
			return std::stod(std::format("{:.6g}", value));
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
		/// <summary>ボタンとして読む（トリガーは半分より押し込んだら）。mouse があれば、マウスのボタンはその値</summary>
		bool ReadControlDown(const InputControl& control, int padIndex, const MouseButtons* mouse) {
			using K = InputControl::Kind;
			switch (control.kind) {
			case K::MouseButton:
				return mouse ? mouse->down[control.code] : Input::GetInstance()->PushMouseButton(control.code);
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

		// ===== 読む物1つが、この更新で押し始めたか =====
		/// <summary>押して決めるための判定（前のフレームは押していなくて、今は押している）</summary>
		bool ReadControlTriggered(const InputControl& control, int padIndex) {
			using K = InputControl::Kind;
			Input* input = Input::GetInstance();
			XINPUT_STATE now{};
			XINPUT_STATE before{};
			// パッドは今と前のフレームの両方が読めたときだけ
			auto readPad = [&] {return input->GetJoystickState(padIndex, now) && input->GetJoystickStatePrevious(padIndex, before); };
			switch (control.kind) {
			case K::Key:
				// ウィンドウに戻った最初のフレームは立たない（Alt+Tab の Alt を拾わない。Input の中で見ている）
				return input->TriggerKey(static_cast<BYTE>(control.code));
			case K::PadButton:
				return readPad() && (now.Gamepad.wButtons & control.code) != 0 && (before.Gamepad.wButtons & control.code) == 0;
			case K::PadTrigger: {
				if (!readPad()) { return false; }
				const BYTE a = control.code == 0 ? now.Gamepad.bLeftTrigger : now.Gamepad.bRightTrigger;
				const BYTE b = control.code == 0 ? before.Gamepad.bLeftTrigger : before.Gamepad.bRightTrigger;
				return a >= 128 && b < 128;
			}
			case K::PadStick: {
				if (!readPad()) { return false; }
				// 遊びの範囲や、少し倒れたままのスティックで決まらないよう、7割より大きく倒した瞬間だけ
				auto tilt = [&](const XINPUT_STATE& s) {
					const Vector2 v = control.code == 0
						? NormalizeStick(s.Gamepad.sThumbLX, s.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
						: NormalizeStick(s.Gamepad.sThumbRX, s.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
					return v.x * v.x + v.y * v.y;
					};
				return tilt(now) >= 0.49f && tilt(before) < 0.49f;
			}
			default:
				return false;
			}
		}
	}

	//=============================================================================
	// 名前と読む物
	//=============================================================================


	// ===== 名前から読む物を引く =====
	InputControl FindControl(const std::string& name) {
		const auto it = ControlTable().find(name);
		return it == ControlTable().end() ? InputControl{} : it->second;
	}

	// ===== 読む物から名前を引く =====
	std::string ControlName(const InputControl& control) {
		// 表は 90 ほどなので、毎回なめても軽い（同じ物に2つの名前は付けていない）
		for (const auto& [name, c] : ControlTable()) {
			if (c.kind == control.kind && c.code == control.code) { return name; }
		}
		return {};
	}

	// ===== 2軸の1つぶんとして読める物か =====
	bool IsAxisControl(const InputControl& control) {
		return control.kind == InputControl::Kind::PadStick || control.kind == InputControl::Kind::MouseAim;
	}

	// ===== この更新で押し始めた物を探す =====
	std::string FindTriggeredControl(int padIndex, bool sticks) {
		// 表を全部見る（拾いたい物を並べて書くと必ず漏れる。Input::IsAnyKeyTriggered の注意と同じ）
		for (const auto& [name, control] : ControlTable()) {
			// マウスの狙いも2軸の側に入るが、ReadControlTriggered は false を返すので押して決めるでは拾わない
			// （「+ スティック」を押すためにマウスを動かすので、拾うと必ずマウスに決まってしまう
			if ((IsAxisControl(control)) != sticks) { continue; }
			if (ReadControlTriggered(control, padIndex)) { return name; }
		}
		return {};
	}

	// ===== 書ける名前の全部 =====
	const std::vector<std::string>& ControlNames() {
		static const std::vector<std::string> names = [] {
			std::vector<std::string> list;
			for (const auto& [name, control] : ControlTable()) { list.push_back(name); }
			std::sort(list.begin(), list.end());
			return list;
			}();
		return names;
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== ファイルから割り当ての表を読む =====
	std::shared_ptr<InputMap> InputMap::Load(const std::string& path) {
		// --- ファイルを読む ---
		std::ifstream file(path);
		if (!file.is_open()) {
			ReportProblem("[Input] map not found: " + path + "\n");
			return nullptr;
		}
		// ordered_json はキーを書いた順に持つ（json は名前順に並べ替える）。操作の並びをファイルのまま保つため
		const ordered_json root = ordered_json::parse(file, nullptr, false);
		if (root.is_discarded() || !root.is_object()) {
			ReportProblem("[Input] map is not valid JSON: " + path + "\n");
			return nullptr;
		}
		return Parse(root, path);
	}

	// ===== JSON から表を作る =====
	std::shared_ptr<InputMap> InputMap::Parse(const ordered_json& root, const std::string& where, std::vector<std::string>* errors) {
		auto map = std::make_shared<InputMap>();
		// value() はコピーを返すので、範囲 for の前に変数で受ける（SceneSerializer と同じ注意）
		const ordered_json actions = root.value("actions", ordered_json::object());
		if (!actions.is_object()) {
			Complain("\"actions\" must be an object", where, errors);
			return map;
		}
		for (const auto& [name, value] : actions.items()) {
			map->actions_.push_back(ParseAction(name, value, where, errors));
		}
		return map;
	}

	// ===== 操作1つぶんを読む =====
	InputActionDef InputMap::ParseAction(const std::string& name, const ordered_json& a, const std::string& where, std::vector<std::string>* errors) {
		InputActionDef def;
		def.name = name;
		const std::string at = where + " (action " + name + ")";
		if (!a.is_object()) {
			Complain("an action must be an object", at, errors);
			return def;
		}

		// --- キーの打ち間違いを知らせる（黙って既定値にしない） ---
		for (const auto& [key, value] : a.items()) {
			if (key.starts_with("_")) { continue; } // "_" で始まるキーはメモ
			if (key == "type" || key == "bindings" || key == "doubleTapSeconds" || key == "doubleTap") { continue; }
			Complain("unknown key \"" + key + "\"", at, errors);
		}

		// --- 種類と猶予 ---
		const std::string type = a.value("type", std::string("button"));
		if (type != "button" && type != "axis2") { Complain("type must be \"button\" or \"axis2\": " + type, at, errors); }
		def.type = type == "axis2" ? InputActionType::Axis2 : InputActionType::Button;
		def.doubleTapSeconds = a.value("doubleTapSeconds", 0.0f);
		// 前はフレーム数で "doubleTap" と書いていた。黙って無視すると猶予が無くなるので知らせる
		if (a.contains("doubleTap")) { Complain("\"doubleTap\" (frames) is now \"doubleTapSeconds\" (seconds)", at, errors); }

		// --- 割り当てを読む ---
		const ordered_json bindings = a.value("bindings", ordered_json::array());
		for (const ordered_json& b : bindings) {
			InputBinding binding;
			if (b.is_object()) {
				// 上下左右の4つで1本の2軸を作る（WASD や十字キー）。書いていない向きは空のまま
				binding.isComposite = true;
				if (b.contains("up")) { binding.up = ParseControl(b["up"], at, errors); }
				if (b.contains("down")) { binding.down = ParseControl(b["down"], at, errors); }
				if (b.contains("left")) { binding.left = ParseControl(b["left"], at, errors); }
				if (b.contains("right")) { binding.right = ParseControl(b["right"], at, errors); }
			} else {
				binding.control = ParseControl(b, at, errors);
				if (!binding.control.IsValid()) { continue; }
			}
			def.bindings.push_back(binding);
		}
		return def;
	}

	//=============================================================================
	// 書き出し
	//=============================================================================


	// ===== 表をファイルの形にする =====
	ordered_json InputMap::ToJson() const {
		ordered_json actions = ordered_json::object();
		for (const InputActionDef& def : actions_) { actions[def.name] = ActionToJson(def); }
		return ordered_json{ { "actions", actions } };
	}

	// ===== 操作1つぶんをファイルの形にする =====
	ordered_json InputMap::ActionToJson(const InputActionDef& def) {
		// キーの並びは手で書いていた形と同じ（type → bindings → doubleTapSeconds）
		ordered_json a = ordered_json::object();
		a["type"] = def.type == InputActionType::Axis2 ? "axis2" : "button";
		ordered_json bindings = ordered_json::array();
		for (const InputBinding& b : def.bindings) {
			if (b.isComposite) {
				// 空の向きは書かない（読むときも空のまま）
				const std::array<std::pair<const char*, const InputControl*>, 4> parts = { {
					{ "up", &b.up }, { "down", &b.down }, { "left", &b.left }, { "right", &b.right },
				} };
				ordered_json composite = ordered_json::object();
				for (const auto& [key, control] : parts) {
					if (control->IsValid()) { composite[key] = ControlName(*control); }
				}
				bindings.push_back(composite);
			} else if (b.control.IsValid()) {
				bindings.push_back(ControlName(b.control));
			}
		}
		a["bindings"] = bindings;
		// 0 は「数えない」なので書かない（手で書いた表と同じ見た目）
		if (def.doubleTapSeconds > 0.0f) { a["doubleTapSeconds"] = RoundForFile(def.doubleTapSeconds); }
		return a;
	}

	//=============================================================================
	// 引く
	//=============================================================================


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
	bool ReadButton(const InputBinding& binding, int padIndex, const MouseButtons* mouse) {
		if (binding.isComposite) {
			return ReadControlDown(binding.up, padIndex, mouse) || ReadControlDown(binding.down, padIndex, mouse)
				|| ReadControlDown(binding.left, padIndex, mouse) || ReadControlDown(binding.right, padIndex, mouse);
		}
		return ReadControlDown(binding.control, padIndex, mouse);
	}

	// ===== 割り当て1つを2軸として読む =====
	Vector2 ReadAxis2(const InputBinding& binding, int padIndex, const MouseButtons* mouse) {
		// Mouse.Aim はここでは 0（プレイヤーの位置が要るので PlayerInputSystem が埋める）
		Vector2 v = { 0.0f, 0.0f };
		if (binding.isComposite) {
			if (ReadControlDown(binding.up, padIndex, mouse)) { v.y += 1.0f; }
			if (ReadControlDown(binding.down, padIndex, mouse)) { v.y -= 1.0f; }
			if (ReadControlDown(binding.right, padIndex, mouse)) { v.x += 1.0f; }
			if (ReadControlDown(binding.left, padIndex, mouse)) { v.x -= 1.0f; }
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
