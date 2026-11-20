# 入力の割り当てをエディタで直す ① 表を書き出す・共有して書き換えで読み直す

全2回のうちの1回目。この回だけでも「`resources/input/*.json` を書き換えると、動いているゲームにそのまま効く」ようになる。

| 回 | 中身 |
|---|---|
| **① 今回** | `InputMap` を JSON に書き出せるようにする・同じファイルの表を1つにまとめて配る（`InputMapLibrary`）・書き換えを見て読み直す・窓口の `inputmap.*` |
| ② | 窓（`InputMapEditor`）・押して決める（`FindTriggeredControl`）・待っている間はゲームへ入力を渡さない（`docs/impl/input_editor_2_window.md`） |

## 何を・なぜ（設計の要点）
- **作る人が、エディタでゲームの既定の割り当て（`Games/<名前>/resources/input/*.json`）を直す道具。** 遊ぶ人がゲームの中で変える機能は今回は作らない（2026-11-20 にユーザーと決めた）。
- **今は読むだけで、書き出す関数が無い。** `"Key.Space"` → `DIK_SPACE` の向きの表しか無いので、逆向き（`ControlName`）と、表 → JSON（`InputMap::ToJson`）を足す。読むのは `ordered_json` に替えて、**ファイルに書いた操作の並びを保つ**（今の `json` は名前順に並べ替えるので、保存すると並びが崩れる）。
- **同じファイルの表は1つにして配る（`InputMapLibrary`）。** 今は `InputCommand` が1つずつ自分で読んでいるので、エディタが保存しても誰も気づかない。Library が「パス → 表」を持ち、保存したら差し替え、手で書き換えたら（約0.5秒ごとに書いた時刻を見て）読み直す。`InputCommand` は毎回の更新で Library から受け取り、**表が替わったら状態を名前で引き継ぐ**（押しっぱなしが「押した瞬間」にならない）。
- **読み直して壊れていたら前の表のまま動かす。** 手で書いている途中で保存すると壊れた JSON になるため（問題は出す）。
- **窓口の命令はゲームが持つ**（`ScriptFiles` と同じく1回だけ載せる）。②の窓が無い Development でも、台本で「書き換えたらすぐ効く」を確かめられる。書けるのは `resources/input/<名前>.json` だけ（窓口から好きなファイルを書けないように）。
- **形を縛る確認を足す。** 知らないキー（`bindings` の打ち間違いなど）・`type` の打ち間違いを問題にする（黙って既定値になるのを防ぐ。直下の CLAUDE.md の決まり）。

## 変えるファイル
| ファイル | 中身 |
|---|---|
| `project/EwanEngine/ECS/Input/InputMap.h` | 全文を置き換える（`Parse`・`ParseAction`・`ToJson`・`EditActions`・名前と読む物の行き来） |
| `project/EwanEngine/ECS/Input/InputMap.cpp` | include・内部の道具・「読み込み」を置き換え、「名前と読む物」を足す |
| `project/EwanEngine/ECS/Input/InputMapLibrary.h` / `.cpp` | **新しく作る** |
| `project/EwanEngine/ECS/Input/InputSystems.cpp` | `EnsureMap` を Library から受け取る形に・状態の引き継ぎ |
| `project/EwanEngine/ECS/Input/InputComponents.h` | `runtime.map` のコメントだけ |
| `project/EwanEngine/Framework/DataDrivenGame.cpp` | 命令を載せる・毎フレーム書き換えを見る・終わりで空にする |
| `project/EwanEngine/EwanEngine.vcxproj` / `.filters` | 新しいファイル2つ |
| `Games/Sandbox/resources/input/test_rebind.json` | **新しく作る**（台本の練習台） |
| `Games/Sandbox/resources/tests/input_map.json` | **新しく作る**（台本） |
| 文書 | `docs/design/input_map_editor.md`（新しく）・直下の CLAUDE.md の表・`ECS/CLAUDE.md` の「入力」・`docs/design/remote_console.md`・`docs/design/tests.md`・手引き 6 章・`docs/history.md` |

---

## 手順 1. `InputMap.h` を置き換える
`project/EwanEngine/ECS/Input/InputMap.h` の**全文**をこれにする（`InputControl`・`InputBinding`・`InputActionDef` は前と同じ。変わったのは include・`InputMap` のクラス・「名前と読む物」の3つの関数）。

```cpp
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// InputControl（読める物1つ）
	//=============================================================================


	/// <summary>キー1つ・パッドのボタン1つ・スティック1本など、読める物1つ</summary>
	struct InputControl {
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右</summary>
		int code = 0;

		bool IsValid() const { return kind != Kind::None; }
	};

	//=============================================================================
	// InputBinding（割り当て1つ）
	//=============================================================================


	/// <summary>
	/// 割り当て1つ。ボタンなら `control`、2軸なら `control`（スティック）か上下左右の4つ。
	/// </summary>
	struct InputBinding {
		InputControl control;
		InputControl up, down, left, right;
		bool isComposite = false;
	};

	//=============================================================================
	// InputActionDef（操作1つぶんの定義）
	//=============================================================================


	enum class InputActionType { Button, Axis2 };

	/// <summary>
	/// 操作1つぶんの定義（"Move" や "Jump"）。**名前も判定の猶予（秒）も JSON に書きます。**
	/// </summary>
	struct InputActionDef {
		std::string name;
		InputActionType type = InputActionType::Button;
		std::vector<InputBinding> bindings;
		/// <summary>
		/// 0 より大きいと、この秒数以内の2回目をダブルタップにします（JSON の `doubleTapSeconds`）。
		/// 2回目が来ないまま過ぎたら「単押し確定」が立ちます（2軸は同じ方向に入れ直したときだけ）。
		/// 人の手の速さの猶予なので、スロー・ヒットストップに左右されない時間で数えます
		/// </summary>
		float doubleTapSeconds = 0.0f;
	};

	//=============================================================================
	// InputMap（入力の割り当ての表）
	//=============================================================================


	/// <summary>
	/// 入力の割り当ての表（`resources/input/*.json`）。形はこう:
	/// </summary>
	/// <remarks>
	/// <code>
	/// { "actions": {
	///     "Move": { "type": "axis2", "bindings": [ { "up": "Key.W", "down": "Key.S", "left": "Key.A", "right": "Key.D" }, "Pad.LeftStick" ] },
	///     "Jump": { "type": "button", "bindings": [ "Key.Space", "Pad.A" ], "doubleTapSeconds": 0.2 }
	/// } }
	/// </code>
	/// 書ける名前は InputMap.cpp の表を見てください（Key.A〜Z、Key.Space、Pad.A、Pad.LT、Pad.DPadUp など）。
	/// 知らない名前・知らないキーは問題として出して飛ばします。操作はファイルに書いた順に並びます。
	///
	/// **人間の入力（割り当て）と、AI も使う判定（doubleTap）の両方がこの1枚に入っています。**
	/// AI は bindings を使わず、actions の名前と判定だけを使います。
	///
	/// ゲームの中では `InputMapLibrary` が同じファイルの表を1つにして配ります（書き換えたら差し替わる）。
	/// </remarks>
	class InputMap {
	public:
		// --- 読む ---
		/// <summary>ファイルから読む。読めなければ nullptr（理由は問題として出す）</summary>
		static std::shared_ptr<InputMap> Load(const std::string& path);
		/// <summary>
		/// JSON（ファイルの中身と同じ形）から作る。`where` は問題の頭に付ける場所（ファイルのパス）。
		/// `errors` を渡すと、知らない名前などを問題にせず、そこへ入れる（窓口の命令で断るため）
		/// </summary>
		static std::shared_ptr<InputMap> Parse(const nlohmann::ordered_json& root, const std::string& where, std::vector<std::string>* errors = nullptr);
		/// <summary>操作1つぶん（"actions" の中の1つ）を読む。`errors` は Parse と同じ</summary>
		static InputActionDef ParseAction(const std::string& name, const nlohmann::ordered_json& value, const std::string& where, std::vector<std::string>* errors = nullptr);

		// --- 書く ---
		/// <summary>ファイルに書く形（Load の逆）。操作は並びのまま</summary>
		nlohmann::ordered_json ToJson() const;
		/// <summary>操作1つぶんの形（"actions" の中の1つ）</summary>
		static nlohmann::ordered_json ActionToJson(const InputActionDef& def);

		// --- 引く ---
		const std::vector<InputActionDef>& GetActions() const { return actions_; }
		/// <summary>
		/// 書き換える用。**エディタや窓口の命令が持つ写しにだけ使う。**
		/// InputMapLibrary が配っている表を直接書き換えると、動いている InputCommand の状態と並びがずれる
		/// </summary>
		std::vector<InputActionDef>& EditActions() { return actions_; }

		/// <summary>無ければ -1</summary>
		int FindIndex(const std::string& name) const;

	private:
		std::vector<InputActionDef> actions_;
	};

	//=============================================================================
	// 名前と読む物
	//=============================================================================


	/// <summary>JSON に書く名前（"Key.Space"）→ 読む物。知らない名前なら Kind::None</summary>
	InputControl FindControl(const std::string& name);
	/// <summary>読む物 → JSON に書く名前。表に無ければ空</summary>
	std::string ControlName(const InputControl& control);
	/// <summary>JSON に書ける名前の全部（名前順）。エディタの一覧と窓口の inputmap.list が使う</summary>
	const std::vector<std::string>& ControlNames();

	//=============================================================================
	// デバイスから読む
	//=============================================================================


	/// <summary>デバイスから読みます。ボタンは押していれば true、2軸は長さ1までに丸めた値</summary>
	bool ReadButton(const InputBinding& binding, int padIndex);
	MyMath::Vector2 ReadAxis2(const InputBinding& binding, int padIndex);
}
```

## 手順 2. `InputMap.cpp` を直す

### 2-1. include と using
置き換え前:
```cpp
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
```
置き換え後:
```cpp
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
```

### 2-2. 内部の道具の「JSON の名前を読む物に直す」を置き換える
`namespace {` の中の `ParseControl` を、関数ごと置き換える。

置き換え前:
```cpp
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
```
置き換え後:
```cpp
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
```

### 2-3. 「名前と読む物」を足す
内部の道具の `namespace { ... }` の閉じ括弧の**すぐ後**（`// 読み込み` の大見出しの前）に足す。

```cpp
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
```

### 2-4. 「読み込み」を置き換える
`// 読み込み` の大見出しから、`InputMap::FindIndex` の終わりまでを置き換える（`// デバイスから読む` の大見出しの前まで）。

置き換え前（今の `InputMap::Load` と `InputMap::FindIndex`）:
```cpp
	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== JSON から割り当ての表を読む =====
	std::shared_ptr<InputMap> InputMap::Load(const std::string& path) {
		...（今の中身）
	}

	// ===== 操作の番号を名前で引く =====
	int InputMap::FindIndex(const std::string& name) const {
		...
	}
```
置き換え後:
```cpp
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
```
- `ParseControl` は `ControlTable()` を直接引いている。`FindControl` は「名前と読む物」で外へ出すための物で、中身は同じ。
- 前は「オブジェクトでない操作」を黙って飛ばしていたが、今は問題を出して割り当て無しの操作として残す（名前は C# から引かれているかもしれないので、消すより残す方が気づきやすい）。

## 手順 3. `InputMapLibrary` を作る

### 3-1. 新しいファイル `project/EwanEngine/ECS/Input/InputMapLibrary.h`
```cpp
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "InputMap.h"

/// 割り当ての表（resources/input/*.json）を、パスごとに1つにして配る。
///
/// - `InputCommand` は毎回の更新で `Get` から受け取る。同じファイルを使う物は同じ表を指す。
/// - `Save` で書いたら、その場で配る表を差し替える（エディタ・窓口の inputmap.set）。
/// - 手で書き換えたら `Poll` が気づいて読み直す（約0.5秒ごと）。読み直して壊れていたら、前の表のまま動かす。
/// - 配る表は書き換えない。直すときは写しを取って `Save` する（`InputMap::EditActions` は写しにだけ使う）。
/// - パスはゲームのフォルダから（`resources/input/default.json`。InputCommand の `map` と同じ書き方）。
namespace EwanEngine::InputMapLibrary {

	/// <summary>表の置き場所（ゲームのフォルダから）</summary>
	inline constexpr const char* kDirectory = "resources/input";

	// --- 配る ---
	/// <summary>
	/// パスの表。初めて頼まれたときに読む。読めなければ nullptr（問題は1回だけ。直したら Poll が読み直す）
	/// </summary>
	std::shared_ptr<InputMap> Get(const std::string& path);
	/// <summary>今すぐ読み直す（Inspector の「読み直す」）。壊れていれば nullptr になる</summary>
	void Reload(const std::string& path);
	/// <summary>読んだファイルの書き換えを見る。毎フレーム呼ぶ（中で間引く）</summary>
	void Poll();

	// --- 書く ---
	/// <summary>ファイルに書いて、配る表を差し替える。書けなければ false と error</summary>
	bool Save(const std::string& path, const InputMap& map, std::string* error = nullptr);
	/// <summary>`resources/input/<名前>.json` の形か（窓口とエディタが書いてよいファイル）</summary>
	bool IsEditablePath(const std::string& path);

	// --- 一覧・片付け ---
	/// <summary>`resources/input/*.json` のパス（名前順）</summary>
	std::vector<std::string> ListFiles();
	/// <summary>覚えている表を全部捨てる（別のゲームを開くとき。パスはゲームのフォルダからなので）</summary>
	void Clear();
	/// <summary>窓口の命令 inputmap.list / get / set を載せる（1回だけ）</summary>
	void RegisterRemoteCommands();
}
```

### 3-2. 新しいファイル `project/EwanEngine/ECS/Input/InputMapLibrary.cpp`
```cpp
#include "InputMapLibrary.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <unordered_map>

#include "externals/nlohmann/json.hpp"

#include "ECS/SceneSerializer.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine::InputMapLibrary {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>書き換えを見る間隔（Poll の回数。毎フレーム呼ぶので約0.5秒）</summary>
		constexpr int kPollInterval = 30;

		/// <summary>覚えている表1つ</summary>
		struct Entry {
			/// <summary>配っている表。読めなければ nullptr</summary>
			std::shared_ptr<InputMap> map;
			/// <summary>読んだときのファイルの時刻（無ければ空の値）</summary>
			fs::file_time_type time{};
		};

		std::unordered_map<std::string, Entry> g_entries;
		int g_pollCounter = 0;
		bool g_commandsRegistered = false;

		// ===== UTF-8 の文字をパスにする =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== ファイルの書いた時刻 =====
		/// <summary>無い・読めないなら空の値（あとで作られたら時刻が変わって気づける）</summary>
		fs::file_time_type WriteTime(const std::string& path) {
			std::error_code ec;
			const fs::file_time_type time = fs::last_write_time(ToPath(path), ec);
			return ec ? fs::file_time_type{} : time;
		}

		// ===== 窓口の答えにする =====
		/// <summary>ordered_json と json は別の型なので、文字を通して写す</summary>
		json ToReply(const InputMap& map) { return json::parse(map.ToJson().dump()); }
	}

	//=============================================================================
	// 配る
	//=============================================================================


	// ===== パスの表 =====
	std::shared_ptr<InputMap> Get(const std::string& path) {
		auto it = g_entries.find(path);
		if (it == g_entries.end()) {
			// 初めて頼まれた: 読んで覚える（読めなくても覚える。毎回読み直して問題を出し続けないため）
			Entry entry;
			entry.time = WriteTime(path);
			entry.map = InputMap::Load(path);
			it = g_entries.emplace(path, std::move(entry)).first;
		}
		return it->second.map;
	}

	// ===== 今すぐ読み直す =====
	void Reload(const std::string& path) {
		Entry& entry = g_entries[path];
		entry.time = WriteTime(path);
		entry.map = InputMap::Load(path);
	}

	// ===== 書き換えを見る =====
	void Poll() {
		if (++g_pollCounter < kPollInterval) { return; }
		g_pollCounter = 0;
		for (auto& [path, entry] : g_entries) {
			const fs::file_time_type time = WriteTime(path);
			if (time == entry.time) { continue; }
			entry.time = time;
			// 書きかけで壊れた JSON のときは、前の表のまま動かす（問題は Load が出す）
			if (std::shared_ptr<InputMap> map = InputMap::Load(path)) {
				entry.map = std::move(map);
				Log("[Input] reloaded " + path + "\n");
			}
		}
	}

	//=============================================================================
	// 書く
	//=============================================================================


	// ===== ファイルに書いて差し替える =====
	bool Save(const std::string& path, const InputMap& map, std::string* error) {
		// --- 書く ---
		// 新しいゲームには resources/input が無いことがあるので、フォルダから作る
		std::error_code ec;
		fs::create_directories(ToPath(path).parent_path(), ec);
		{
			std::ofstream file(ToPath(path));
			if (!file.is_open()) {
				if (error) { *error = "cannot write " + path; }
				return false;
			}
			// シーンと同じ書き方（数・文字だけの配列は1行。git の差分を読めるように）
			file << SceneSerializer::ToText(map.ToJson());
		} // ここでファイルを閉じてから時刻を読む

		// --- 配る表を差し替える ---
		// 写しを配る（呼んだ側が持っている map をこの後も書き換えるため）
		Entry& entry = g_entries[path];
		entry.map = std::make_shared<InputMap>(map);
		entry.time = WriteTime(path);
		return true;
	}

	// ===== 書いてよいファイルか =====
	bool IsEditablePath(const std::string& path) {
		const std::string prefix = std::string(kDirectory) + "/";
		// resources/input の直下の .json だけ（.. や \ で外へ出ない・下のフォルダへも行かない）
		return path.starts_with(prefix) && path.ends_with(".json") && path.size() > prefix.size() + 5
			&& path.find("..") == std::string::npos && path.find('\\') == std::string::npos
			&& path.find('/', prefix.size()) == std::string::npos;
	}

	//=============================================================================
	// 一覧・片付け
	//=============================================================================


	// ===== resources/input の表の一覧 =====
	std::vector<std::string> ListFiles() {
		std::vector<std::string> files;
		std::error_code ec;
		// directory_iterator はフォルダの直下を1つずつ回す（ec 付きなら、フォルダが無くても投げずに空）
		for (const fs::directory_entry& e : fs::directory_iterator(ToPath(kDirectory), ec)) {
			if (!e.is_regular_file() || e.path().extension() != ".json") { continue; }
			const std::u8string name = e.path().filename().u8string();
			files.push_back(std::string(kDirectory) + "/" + std::string(name.begin(), name.end()));
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	// ===== 覚えている表を全部捨てる =====
	void Clear() {
		g_entries.clear();
		g_pollCounter = 0;
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== inputmap.* を載せる =====
	void RegisterRemoteCommands() {
		if (g_commandsRegistered) { return; }
		g_commandsRegistered = true;
		using Result = std::optional<json>;

		// --- 一覧 ---
		RemoteConsole::Register("inputmap.list", "input map files (resources/input/*.json) and the control names you can bind",
			[](const json&, uint64_t) -> Result {
				return json{ { "files", ListFiles() }, { "controls", ControlNames() } };
			});

		// --- 読む ---
		RemoteConsole::Register("inputmap.get", "an input map as the game uses it now (same shape as the file). args: {file: \"resources/input/default.json\"}",
			[](const json& args, uint64_t) -> Result {
				const std::string path = args.at("file").get<std::string>();
				const std::shared_ptr<InputMap> map = Get(path);
				if (!map) { throw std::runtime_error("cannot read " + path); }
				return ToReply(*map);
			});

		// --- 1つ書き換えて保存 ---
		RemoteConsole::Register("inputmap.set",
			"add or replace one action (value: {type, bindings, doubleTapSeconds?}) or remove it (value: null), and save the file at once. "
			"args: {file: \"resources/input/<name>.json\", action, value}",
			[](const json& args, uint64_t) -> Result {
				const std::string path = args.at("file").get<std::string>();
				if (!IsEditablePath(path)) { throw std::runtime_error("file must be resources/input/<name>.json: " + path); }
				const std::string name = args.at("action").get<std::string>();
				if (name.empty()) { throw std::runtime_error("action name is empty"); }

				// 配っている表は書き換えず、写しを直して Save で差し替える（無いファイルなら空から作る）
				InputMap map;
				if (fs::exists(ToPath(path))) {
					const std::shared_ptr<InputMap> current = Get(path);
					if (!current) { throw std::runtime_error("cannot read " + path + " (fix the JSON first)"); }
					map = *current;
				}
				std::vector<InputActionDef>& actions = map.EditActions();
				const int index = map.FindIndex(name);
				const json& value = args.at("value");
				if (value.is_null()) {
					if (index < 0) { throw std::runtime_error("no action " + name + " in " + path); }
					actions.erase(actions.begin() + index);
				} else {
					// 知らない名前があれば、書かずに断る（ファイルを読むときと違って、飛ばして書くと気づけない）
					std::vector<std::string> errors;
					InputActionDef def = InputMap::ParseAction(name, ordered_json::parse(value.dump()), path, &errors);
					if (!errors.empty()) { throw std::runtime_error(errors.front()); }
					if (index >= 0) { actions[index] = std::move(def); } else { actions.push_back(std::move(def)); }
				}

				std::string error;
				if (!Save(path, map, &error)) { throw std::runtime_error(error); }
				return ToReply(map);
			});
	}
}
```

## 手順 4. `InputSystems.cpp` を Library から受け取る形にする

### 4-1. include
置き換え前:
```cpp
#include "InputComponents.h"
#include "ECS/Collision/CharacterBody.h"
```
置き換え後:
```cpp
#include "InputComponents.h"
#include "InputMapLibrary.h"
#include "ECS/Collision/CharacterBody.h"
```

### 4-2. `EnsureMap` を置き換えて、状態の引き継ぎを足す
内部の道具（判定）の `namespace {` の中の `EnsureMap` を、関数ごと置き換える。

置き換え前:
```cpp
		// ===== 割り当ての表を読む（変わったときだけ） =====
		/// <summary>map の名前が変わった・読み直しを頼まれたときに読みます。状態は全部まっさらに戻る</summary>
		void EnsureMap(InputCommandComponent& command) {
			auto& rt = command.runtime;
			if (rt.loadedPath == command.map && !rt.reloadRequested) { return; }
			rt.reloadRequested = false;
			rt.loadedPath = command.map;
			rt.map = InputMap::Load(command.map);
			rt.actions.assign(rt.map ? rt.map->GetActions().size() : 0, InputActionState{});
		}
```
置き換え後:
```cpp
		// ===== 表が替わったときに状態を作り直す =====
		/// <summary>
		/// 同じファイルの表が差し替わったとき（`carry`）は、名前と種類が同じ操作の状態（押している・ダブルタップの待ち）を引き継ぐ。
		/// 並びが変わっても名前で合わせるので、エディタで操作を足しても、押しっぱなしが「押した瞬間」にならない。
		/// 別のファイルに替えたときは、全部まっさらから
		/// </summary>
		void RebuildStates(InputCommandComponent::Runtime& rt, const std::shared_ptr<InputMap>& next, bool carry) {
			std::vector<InputActionState> states(next ? next->GetActions().size() : 0);
			if (carry && rt.map && next) {
				// --- 状態を名前で引き継ぐ ---
				const auto& oldDefs = rt.map->GetActions();
				const auto& newDefs = next->GetActions();
				for (size_t i = 0; i < newDefs.size(); ++i) {
					const int old = rt.map->FindIndex(newDefs[i].name);
					if (old >= 0 && old < static_cast<int>(rt.actions.size()) && oldDefs[old].type == newDefs[i].type) {
						states[i] = rt.actions[old];
					}
				}
				// --- 外から入れている入力（input.press）の番号も名前で付け替える ---
				for (auto& injection : rt.injections) {
					const bool valid = injection.action >= 0 && injection.action < static_cast<int>(oldDefs.size());
					injection.action = valid ? next->FindIndex(oldDefs[injection.action].name) : -1;
				}
				// 無くなった操作の分は捨てる（std::erase_if は条件に合う要素を全部取り除く）
				std::erase_if(rt.injections, [](const auto& injection) { return injection.action < 0; });
			} else {
				// 別のファイル: 番号の意味が変わるので、外から入れている入力も捨てる
				rt.injections.clear();
			}
			rt.actions = std::move(states);
		}

		// ===== 割り当ての表を受け取る（替わったときだけ作り直す） =====
		/// <summary>
		/// 表は InputMapLibrary から毎回受け取る（同じファイルを使う物は同じ表。保存・書き換えで差し替わる）。
		/// map の名前が変わったら状態はまっさら、同じファイルの表が差し替わったら名前で引き継ぐ
		/// </summary>
		void EnsureMap(InputCommandComponent& command) {
			auto& rt = command.runtime;
			// Inspector の「読み直す」: 同じファイルを使う物みんなの表を読み直す
			if (rt.reloadRequested) {
				rt.reloadRequested = false;
				InputMapLibrary::Reload(command.map);
			}
			std::shared_ptr<InputMap> map = InputMapLibrary::Get(command.map);
			const bool samePath = rt.loadedPath == command.map;
			if (samePath && map == rt.map) { return; }
			RebuildStates(rt, map, samePath);
			rt.loadedPath = command.map;
			rt.map = std::move(map);
		}
```
- `Get` は毎回の更新でエンティティごとに呼ぶが、中は文字で引く表を1回見るだけ。読めないファイルは nullptr を覚えているので、毎回読み直して問題を出し続けることはない。

## 手順 5. `InputComponents.h` のコメント
置き換え前:
```cpp
		struct Runtime {
			std::shared_ptr<InputMap> map;
```
置き換え後:
```cpp
		struct Runtime {
			/// <summary>InputMapLibrary が配る表（同じファイルを使う物で共有。保存・書き換えで差し替わる。書き換えない）</summary>
			std::shared_ptr<InputMap> map;
```

## 手順 6. `DataDrivenGame.cpp` から呼ぶ

### 6-1. include
置き換え前:
```cpp
#include "ECS/Collision/ColliderGizmo.h"
```
置き換え後:
```cpp
#include "ECS/Collision/ColliderGizmo.h"
#include "ECS/Input/InputMapLibrary.h"
```

### 6-2. 命令を載せる（`Initialize`）
置き換え前:
```cpp
		GameAudio::RegisterRemoteCommands();
		ScriptFiles::RegisterRemoteCommands();
```
置き換え後:
```cpp
		GameAudio::RegisterRemoteCommands();
		ScriptFiles::RegisterRemoteCommands();
		InputMapLibrary::RegisterRemoteCommands();
```

### 6-3. 毎フレーム書き換えを見る（`Update`）
置き換え前:
```cpp
	void DataDrivenGame::Update() {
		// 更新の頭で。スクリプトの入れ替えは物を捨てるので、シーンが回る前のここでやる
		ScriptHost::Update();
		scenes_.Update();
```
置き換え後:
```cpp
	void DataDrivenGame::Update() {
		// 更新の頭で。スクリプトの入れ替えは物を捨てるので、シーンが回る前のここでやる
		ScriptHost::Update();
		// 割り当ての表の書き換えを見る（止めている間も。シーンのシステムに置くと、止めている間は回らない）
		InputMapLibrary::Poll();
		scenes_.Update();
```

### 6-4. 終わりで空にする（`Finalize`）
置き換え前:
```cpp
		scenes_.Clear();
		flow_.reset();
		GameAudio::Shutdown();
```
置き換え後:
```cpp
		scenes_.Clear();
		flow_.reset();
		// パスはゲームのフォルダからなので、別のゲームを開く前に忘れる
		InputMapLibrary::Clear();
		GameAudio::Shutdown();
```

## 手順 7. プロジェクトにファイルを足す
`project/EwanEngine/EwanEngine.vcxproj`（UTF-8 BOM・CRLF のまま）:
- `<ClCompile Include="ECS\Input\InputSystems.cpp" />` の次の行に `<ClCompile Include="ECS\Input\InputMapLibrary.cpp" />`
- `<ClInclude Include="ECS\Input\InputSystems.h" />` の次の行に `<ClInclude Include="ECS\Input\InputMapLibrary.h" />`

`project/EwanEngine/EwanEngine.vcxproj.filters`:
- `ECS\Input\InputSystems.cpp` の `<ClCompile>` のまとまりの次に
  ```xml
      <ClCompile Include="ECS\Input\InputMapLibrary.cpp">
        <Filter>ECS\Input</Filter>
      </ClCompile>
  ```
- `ECS\Input\InputSystems.h` の `<ClInclude>` のまとまりの次に
  ```xml
      <ClInclude Include="ECS\Input\InputMapLibrary.h">
        <Filter>ECS\Input</Filter>
      </ClInclude>
  ```

Visual Studio の「既存の項目を追加」で足してもよい（そのときはフィルタを `ECS\Input` に）。

## 手順 8. 台本を足す

### 8-1. 練習台 `Games/Sandbox/resources/input/test_rebind.json`（新しく作る）
台本が書き換えて最後に戻すファイル。`default.json` を直接いじらないための写し（`Box` のスクリプトやカメラが `Fire` / `Look` を読むので、中身は `default.json` と同じにしておく）。
保存の形（`SceneSerializer::ToText`）で書いておくと、台本を流したあとも git の差分が出ない。

```json
{
  "actions": {
    "Move": {
      "type": "axis2",
      "bindings": [
        {
          "up": "Key.W",
          "down": "Key.S",
          "left": "Key.A",
          "right": "Key.D"
        },
        "Pad.LeftStick",
        {
          "up": "Pad.DPadUp",
          "down": "Pad.DPadDown",
          "left": "Pad.DPadLeft",
          "right": "Pad.DPadRight"
        }
      ],
      "doubleTapSeconds": 0.2
    },
    "Jump": {
      "type": "button",
      "bindings": [ "Key.Space", "Pad.A" ],
      "doubleTapSeconds": 0.2
    },
    "Fire": {
      "type": "button",
      "bindings": [ "Key.J", "Pad.X" ]
    },
    "Look": {
      "type": "axis2",
      "bindings": [
        "Pad.RightStick",
        {
          "up": "Key.Up",
          "down": "Key.Down",
          "left": "Key.Left",
          "right": "Key.Right"
        }
      ]
    }
  }
}
```
台本を1回流したあとに `git diff` で差が出たら、出た形（保存の形）のまま入れ直す。

### 8-2. 台本 `Games/Sandbox/resources/tests/input_map.json`（新しく作る）
```json
{
  "description": "割り当ての表: 書き出して読み戻せる・窓口で書き換えるとファイルに保存され、動いている InputCommand にすぐ効く・状態は名前で引き継ぐ・知らない名前と外のファイルは断る（InputMapLibrary）",
  "scene": "main",
  "steps": [
    { "do": "entity.set", "args": { "name": "Box", "component": "InputCommand", "value": { "map": "resources/input/test_rebind.json" } } },
    { "wait": 0.0333 },

    { "log": "read back what was written by hand" },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Move.bindings.0.up", "equals": "Key.W" },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Move.bindings.1", "equals": "Pad.LeftStick" },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Move.doubleTapSeconds", "near": 0.2 },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Fire.doubleTapSeconds", "missing": true },
    { "expect": "inputmap.list", "at": "files", "contains": "resources/input/test_rebind.json" },
    { "expect": "inputmap.list", "at": "controls", "contains": "Pad.LT" },

    { "log": "add Dash: saved and the running InputCommand knows it at once" },
    { "expect": "input.press", "args": { "name": "Box", "action": "Dash" }, "error": "unknown action" },
    { "do": "inputmap.set", "args": { "file": "resources/input/test_rebind.json", "action": "Dash", "value": { "type": "button", "bindings": [ "Key.LeftShift", "Pad.B" ] } } },
    { "wait": 0.0333 },
    { "do": "input.press", "args": { "name": "Box", "action": "Dash" } },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Dash.bindings.1", "equals": "Pad.B" },

    { "log": "Move still works on the replaced map" },
    { "do": "entity.set", "args": { "name": "Box", "component": "Transform", "value": { "position": [ 0, 0.5, -3 ], "rotation": [ 0, 0, 0 ] } } },
    { "wait": 0.0333 },
    { "do": "input.press", "args": { "name": "Box", "action": "Move", "seconds": 0.1667, "axis": [ 1, 0 ] } },
    { "wait": 0.25 },
    { "expect": "entity.get", "args": { "name": "Box" }, "at": "worldPosition.0", "greater": 1.3 },

    { "log": "refuse unknown names and files outside resources/input" },
    { "expect": "inputmap.set", "args": { "file": "resources/input/test_rebind.json", "action": "Dash", "value": { "type": "button", "bindings": [ "Key.Nope" ] } }, "error": "unknown control" },
    { "expect": "inputmap.set", "args": { "file": "resources/input/test_rebind.json", "action": "Dash", "value": { "type": "buton", "bindings": [ "Key.K" ] } }, "error": "type must be" },
    { "expect": "inputmap.set", "args": { "file": "resources/input/../game.json", "action": "Dash", "value": null }, "error": "resources/input/<name>.json" },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Dash.bindings.0", "equals": "Key.LeftShift" },

    { "log": "remove Dash (the file is back to what it was)" },
    { "do": "inputmap.set", "args": { "file": "resources/input/test_rebind.json", "action": "Dash", "value": null } },
    { "wait": 0.0333 },
    { "expect": "input.press", "args": { "name": "Box", "action": "Dash" }, "error": "unknown action" },
    { "expect": "inputmap.get", "args": { "file": "resources/input/test_rebind.json" }, "at": "actions.Dash", "missing": true }
  ]
}
```
- 最後に `Dash` を消すので、通ればファイルは元のまま（途中で落ちたら `Dash` が残るので、`git checkout` で戻す）。
- `input.press` が通る＝ `Box` の `InputCommand` が新しい表を受け取った、という確かめ方（`entity.get` は保存する値しか返さないので、表の中身は見えない）。

## 手順 9. 文書を直す

### 9-1. 新しい設計文書 `docs/design/input_map_editor.md`
```markdown
# 入力の割り当てを直す（InputMapLibrary・Input Map Editor）

（2026-11-20）

## なぜ要るか
キーとパッドの割り当て（`resources/input/*.json`）は JSON を手で書くしかなかった。名前（`Key.LeftShift`）を覚えていないと書けず、
書いても動いているゲームには効かない（`InputCommand` が1つずつ読んで持っていた）。
作る人がエディタでゲームの既定の割り当てを直せるようにする。**遊ぶ人がゲームの中で変える機能は作らない**（2026-11-20 にユーザーと決めた）。

## 形
| 物 | 中身 | ImGui |
|---|---|---|
| `InputMap`（`ECS/Input/InputMap`） | 読む（`Load`・`Parse`）・書く（`ToJson`）・名前と読む物の行き来（`FindControl`・`ControlName`・`ControlNames`）・押し始めた物を探す（`FindTriggeredControl`。②） | 使わない |
| `InputMapLibrary`（`ECS/Input/InputMapLibrary`） | パスごとに表を1つにして配る・`Save` で差し替える・書き換えを見て読み直す・窓口の `inputmap.*` | 使わない |
| `InputMapEditor`（`ECS/Input/InputMapEditor`。②） | 窓。DataDrivenGame が持つ（Debug だけ）。メニューの Game → Input Map Editor | 使う |

## 決まり
- **配る表は書き換えない。** 直すときは写しを取り、`InputMapLibrary::Save` で書いて差し替える。`InputCommand` は毎回の更新で `Get` から受け取り、表が替わったら**状態を名前で引き継ぐ**（押しっぱなしが「押した瞬間」にならない）。
- **手で書き換えたら約0.5秒で効く**（`DataDrivenGame::Update` が `Poll` を呼ぶ。止めている間も）。読み直して壊れていたら前の表のまま（問題は出す）。
- **操作の並びはファイルのまま**（`ordered_json` で読む）。保存の形はシーンと同じ `SceneSerializer::ToText`（上下左右の4つはキーごとに1行になる）。
- **ファイルを読むときは知らない名前を飛ばして問題に、窓口の命令では断る**（書いてから飛ばすと気づけないため）。知らないキー・`type` の打ち間違いも問題にする。
- 窓口とエディタが書けるのは `resources/input/<名前>.json` だけ（`IsEditablePath`）。
- **エディタは変えたらすぐ保存し、元に戻すは無い**（Game Flow Editor と同じ。git で戻す）。
- **押して決めるのを待っている間と、決めた物を離すまでは、ゲームに入力を渡さない**（`EditorView::IsCapturingInput`。Space を決めたら跳んだ、にならないように）。待つのは5秒、パッドは 0 番。
- 操作の名前を変えても、C# の `Input("Jump")`・シーンの `CommandMove.action` などは書き換えない。窓の「使っている所を探す」で確かめる。

## 使い方
- エディタ: メニューの Game → Input Map Editor（コマンドパレットの「Input Map Editor を出す」）。手引き 6 章。
- 窓口: `inputmap.list`・`inputmap.get {file}`・`inputmap.set {file, action, value}`（`value: null` で消す）。エディタは `inputmap.editor`・`inputmap.editor.state`・`inputmap.capture`（②）。

## 気をつけること
- 表は `InputMap::EditActions` で直せるが、**Library が配っている表に使わない**（動いている InputCommand の状態と並びがずれる）。
- 別のゲームを開くときは `InputMapLibrary::Clear`（パスはゲームのフォルダから）。
- `Mouse.*`（マウスの割り当て）を表に足したら、`FindTriggeredControl` にも拾い方を足す。
```

### 9-2. 直下の `CLAUDE.md` の「設計文書」の表
`docs/design/game_flow.md` の行の次に1行足す:
```markdown
| `docs/design/input_map_editor.md` | 入力の割り当てを直す（表は `InputMapLibrary` が1つにして配る・保存と書き換えですぐ効く・状態は名前で引き継ぐ・Input Map Editor・押して決める間はゲームへ渡さない） |
```

### 9-3. `project/EwanEngine/ECS/CLAUDE.md` の「入力（`Input/`）」
段落の最後（「窓口の `input.press` も入力元の1つ…」の行）の次に足す:
```markdown
割り当ての表は `InputMapLibrary` がパスごとに1つにして配る（保存・書き換えで差し替わり、`InputCommand` は状態を名前で引き継ぐ）。**配る表は書き換えず、写しを直して `Save`**（`docs/design/input_map_editor.md`）。
```

### 9-4. `docs/design/remote_console.md` の命令の表
`script.list` の行の次に1行足す:
```markdown
| `inputmap.list` / `inputmap.get` / `inputmap.set` | / `{file}` / `{file, action, value}` | 割り当ての表の一覧と書ける名前・ゲームが使っている表（ファイルと同じ形）・操作を1つ足す / 置き換える / 消す（`value: null`）してすぐ保存。知らない名前と `resources/input/` の外は断る（`docs/design/input_map_editor.md`） |
```

### 9-5. `docs/design/tests.md` の「Sandbox の台本」の表
`game_flow` の行の次に1行足す:
```markdown
| `input_map` | 割り当ての表: 手で書いた表を読み戻せる・`inputmap.set` で足すとファイルに保存され、動いている InputCommand がすぐ知る・差し替わっても Move で動く・知らない名前・打ち間違えた type・外のファイルは断る・消すと元に戻る（練習台は `resources/input/test_rebind.json`） |
```

### 9-6. 手引き `docs/guide/06_input.md`
頭の日付を `（2026-11-20 時点）` にし、「## 割り当て（`resources/input/default.json`）」の箇条書きの最後（`doubleTapSeconds` の行）の次に足す:
```markdown
- **書き換えて保存すると、動いているゲームにそのまま効く**（約0.5秒。再生を止めなくてよい）。書きかけで壊れた JSON のときは前の割り当てのまま動き、ログに `[Problem]` が出る。
- 知らない名前・知らないキー（`binding` と打ち間違えたなど）もログに `[Problem]` が出る。
- 操作の並びはファイルに書いた順のまま。
```
直したら `node project/tools/guide/build.mjs` で HTML を作り直す。

### 9-7. `docs/history.md`
最後に1行足す:
```markdown
- 2026-11-20: 入力の割り当てをエディタで直す仕組みを設計した（`docs/design/input_map_editor.md`。作る人がゲームの既定の割り当てを直す・専用の窓・変えたらすぐ保存・遊ぶ人の設定画面は作らない。ユーザーと決めた）。① 表の書き出しと `InputMapLibrary`（同じファイルの表を1つにして配る・保存と書き換えですぐ効く・状態は名前で引き継ぐ・窓口の `inputmap.*`・台本 `input_map`）。
```

---

## 軽い解説
- **なぜ表を共有にするのか。** 前は `InputCommand` が1つずつ表を持っていたので、「ファイルが変わった」を知らせる相手がばらばらだった。持ち主を Library の1か所にすると、差し替えは Library の中の `shared_ptr` を1つ付け替えるだけで、受け取る側は「前と違う物を指しているか」を比べるだけで気づける。
- **なぜ状態を名前で引き継ぐのか。** 表が差し替わると操作の番号がずれることがある（足した・並べ替えた）。番号のまま写すと別の操作の状態が入り、まっさらにするとジャンプを押しっぱなしのまま保存した瞬間に「押した瞬間」がもう一度立つ。名前で合わせればどちらも起きない。種類（button / axis2）が変わった操作は意味が変わるのでまっさらにする。
- **なぜ壊れた JSON では前の表のままにするのか。** 手で書いている途中の保存で表が消えると、ゲームの操作が全部効かなくなって、どこが悪いか分かりにくい。問題は出るので、直せばそのまま新しい表になる。
- **なぜ窓口の命令では断るのか。** ファイルを読むときに知らない名前を飛ばすのは「ゲームを止めないため」。窓口は書く側なので、飛ばして書くと打ち間違いが黙って消える。

## 確かめ方
1. ビルド（Debug・Development・Release の3つとも。CI がソリューション全体をビルドするため）:
   ```powershell
   & "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
   ```
2. 自動テスト（`Games/Sandbox` で。Debug と Development）。終了コード 0 ＝全部通った。新しい `input_map` も入る:
   ```powershell
   cd Games\Sandbox; $p = Start-Process ..\..\generated\outputs\EwanEditor\Development\EwanEditor.exe -ArgumentList '-game','Sandbox','-test','resources/tests' -PassThru; $p.WaitForExit(); $p.ExitCode
   ```
   通ったあと `git status` で `test_rebind.json` に差が無いこと（あれば 8-1 のとおり入れ直す）。
3. 起動テスト（終了コード 0。`logs/smoke.png` を見る）:
   ```powershell
   cd Games\Sandbox; $p = Start-Process ..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -ArgumentList '-game','Sandbox','-smoke','-frames','120','-screenshot','logs/smoke.png' -PassThru; $p.WaitForExit(); $p.ExitCode
   ```
4. 手で書き換えて効くか（窓口と手で）:
   - エディタを起動して再生し、`node project/tools/ewan/ewanctl.mjs inputmap.get '{\"file\":\"resources/input/default.json\"}'` で今の表が返ること。
   - `default.json` の `Jump` の `"Key.Space"` を `"Key.K"` に書き換えて保存 → 1秒以内にログに `[Input] reloaded resources/input/default.json` が出て、K キーで Box が跳ぶ（Space では跳ばない）。**確かめたら元に戻す。**
   - わざと `default.json` の `}` を1つ消して保存 → `[Problem]` が出るが、操作はそのまま効く。戻すと `reloaded` が出る。
