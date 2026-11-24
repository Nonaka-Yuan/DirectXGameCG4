# マウスのボタンを割り当てられるようにする（`Mouse.Left` / `Mouse.Right` / `Mouse.Middle`）

全方位シューティングの ③ の追加。マウスで狙うと左手が WASD・右手がマウスになり、J に指が届かない。左クリックで撃てるようにする。
② のエイム（`Mouse.Aim`）が済んでいること。**エンジンの C++** と、割り当ての JSON を1行直す。

## 作る物
```json
"Fire": { "type": "button", "bindings": [ "Pad.RT", "Key.J", "Mouse.Left" ] }
```
C# は変えない（`Input("Fire").Down` のまま。左クリックか RT かを知らない）。

---

## 何を・なぜ（設計の要点）

### 1. 生のボタンではなく「ゲームの絵の上で押し始めたボタン」を渡す
キーと違い、マウスのボタンは**エディタの操作にも使う**。生の値をそのまま渡すと、Inspector の欄を押しただけで弾が出る。そこで、ゲームに渡すのは次の条件を満たすものだけにする。

| 場面 | ゲームに渡すか | 理由 |
|---|---|---|
| ゲームの絵の上で押した | 渡す | |
| 絵の上で押して、押したまま外へ出た | **離すまで渡す** | 振り回して端を越えたとき、撃つのが途切れないように |
| パネルの上で押して、押したまま絵へ入った | 渡さない | パネルのドラッグ（欄の値を動かすなど）で撃たないように |
| Debug ビュー | 渡さない | 左クリックは物を選ぶ・右ボタンはカメラで飛ぶ、に使う |

見るのは**押し始めた瞬間だけ**なので、「押し始めにどこに居たか」を覚える。マウスは1つなので、覚えるのはエンティティではなく `PlayerInputSystem`。

### 2. 読む関数に「マウスのボタン」を渡せるようにする（`MouseButtons`）
`ReadButton` は2か所が使う。
- **ゲーム**（`PlayerInputSystem`）: 上の条件を通した値がほしい。
- **Input Map Editor**: 札が押されているかを緑で見せる。これは生の値でよい。

そこで `ReadButton(binding, pad, const MouseButtons* mouse = nullptr)` とし、**渡せばその値、省けば生の値**を読む。上下左右の4つ（`ReadAxis2`）にマウスのボタンを入れても、同じ条件を通る。

### 3. 押して決めるでは拾わない
`Mouse.Aim` と同じ理由。札を押すのも「やめる」を押すのも左クリックなので、拾うと必ず `Mouse.Left` に決まる。**「+ キー / ボタン」か札を右クリックして、一覧から選ぶ**。

### 4. 台本（`-test`）の間は OS の入力を読まない
② の台本は、ウィンドウの上に本物のマウスがあると落ちることがあった。台本ごとに `PlayerInput` を切って避けていたが、書き忘れるとまた落ちる。`PlayerInputSystem` が**台本の間は何も読まない**ようにして、元から直す（UI はもうそうなっている）。`input.press` は別の道なので今までどおり効く。

---

## 手順 1. 読む物の種類と `MouseButtons` を足す
**`project/EwanEngine/ECS/Input/InputMap.h`**

### 1-a. include
置き換え前:
```cpp
#pragma once
#include <memory>
```
置き換え後:
```cpp
#pragma once
#include <array>
#include <memory>
```

### 1-b. `InputControl`
置き換え前:
```cpp
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick, MouseAim } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右、MouseAim: 0</summary>
```
置き換え後:
```cpp
		/// <summary>
		/// MouseAim: プレイヤーからカーソルの下の地面への向き（2軸）。エンティティの位置が要るので、値は PlayerInput が作る（ReadAxis2 は 0 を返す）
		/// </summary>
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick, MouseAim, MouseButton } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右、MouseAim: 0、MouseButton: 0 が左、1 が右、2 が中央</summary>
```

### 1-c. 読む関数（ファイルの最後の方）
置き換え前:
```cpp
	/// <summary>デバイスから読みます。ボタンは押していれば true、2軸は長さ1までに丸めた値</summary>
	bool ReadButton(const InputBinding& binding, int padIndex);
	MyMath::Vector2 ReadAxis2(const InputBinding& binding, int padIndex);
```
置き換え後:
```cpp
	/// <summary>マウスのボタンを押しているか（0 が左、1 が右、2 が中央）</summary>
	struct MouseButtons {
		std::array<bool, 3> down{};
	};

	/// <summary>
	/// デバイスから読みます。ボタンは押していれば true、2軸は長さ1までに丸めた値。
	/// `mouse` を渡すと、マウスのボタンはその値を使います（ゲーム。絵の上で押し始めた物だけ）。省くと生の値（エディタの札）
	/// </summary>
	bool ReadButton(const InputBinding& binding, int padIndex, const MouseButtons* mouse = nullptr);
	MyMath::Vector2 ReadAxis2(const InputBinding& binding, int padIndex, const MouseButtons* mouse = nullptr);
```

## 手順 2. 表に載せる・読む
**`project/EwanEngine/ECS/Input/InputMap.cpp`**

### 2-a. 表
置き換え前:
```cpp
				t["Mouse.Aim"] = { K::MouseAim,0 };
```
置き換え後:
```cpp
				t["Mouse.Aim"] = { K::MouseAim, 0 };
				// --- マウスのボタン（押して決めるでは拾わない。札を押すのも左クリックなので、必ず Mouse.Left に決まってしまう） ---
				t["Mouse.Left"] = { K::MouseButton, 0 };
				t["Mouse.Right"] = { K::MouseButton, 1 };
				t["Mouse.Middle"] = { K::MouseButton, 2 };
```

### 2-b. `ReadControlDown` の頭
置き換え前:
```cpp
		/// <summary>ボタンとして読む（トリガーは半分より押し込んだら）</summary>
		bool ReadControlDown(const InputControl& control, int padIndex) {
			using K = InputControl::Kind;
			switch (control.kind) {
			case K::Key:
				return Input::GetInstance()->PushKey(static_cast<BYTE>(control.code));
```
置き換え後:
```cpp
		/// <summary>ボタンとして読む（トリガーは半分より押し込んだら）。mouse があれば、マウスのボタンはその値</summary>
		bool ReadControlDown(const InputControl& control, int padIndex, const MouseButtons* mouse) {
			using K = InputControl::Kind;
			switch (control.kind) {
			case K::MouseButton:
				return mouse ? mouse->down[control.code] : Input::GetInstance()->PushMouseButton(control.code);
			case K::Key:
				return Input::GetInstance()->PushKey(static_cast<BYTE>(control.code));
```
`ReadControlTriggered` は変えない（`MouseButton` は `default: return false;` に落ちて、押して決めるでは拾われない）。

### 2-c. `ReadButton`
置き換え前:
```cpp
	bool ReadButton(const InputBinding& binding, int padIndex) {
		if (binding.isComposite) {
			return ReadControlDown(binding.up, padIndex) || ReadControlDown(binding.down, padIndex)
				|| ReadControlDown(binding.left, padIndex) || ReadControlDown(binding.right, padIndex);
		}
		return ReadControlDown(binding.control, padIndex);
	}
```
置き換え後:
```cpp
	bool ReadButton(const InputBinding& binding, int padIndex, const MouseButtons* mouse) {
		if (binding.isComposite) {
			return ReadControlDown(binding.up, padIndex, mouse) || ReadControlDown(binding.down, padIndex, mouse)
				|| ReadControlDown(binding.left, padIndex, mouse) || ReadControlDown(binding.right, padIndex, mouse);
		}
		return ReadControlDown(binding.control, padIndex, mouse);
	}
```

### 2-d. `ReadAxis2` の頭
置き換え前:
```cpp
	Vector2 ReadAxis2(const InputBinding& binding, int padIndex) {
		Vector2 v = { 0.0f, 0.0f };
		if (binding.isComposite) {
			if (ReadControlDown(binding.up, padIndex)) { v.y += 1.0f; }
			if (ReadControlDown(binding.down, padIndex)) { v.y -= 1.0f; }
			if (ReadControlDown(binding.right, padIndex)) { v.x += 1.0f; }
			if (ReadControlDown(binding.left, padIndex)) { v.x -= 1.0f; }
```
置き換え後:
```cpp
	Vector2 ReadAxis2(const InputBinding& binding, int padIndex, const MouseButtons* mouse) {
		// Mouse.Aim はここでは 0（プレイヤーの位置が要るので PlayerInputSystem が埋める）
		Vector2 v = { 0.0f, 0.0f };
		if (binding.isComposite) {
			if (ReadControlDown(binding.up, padIndex, mouse)) { v.y += 1.0f; }
			if (ReadControlDown(binding.down, padIndex, mouse)) { v.y -= 1.0f; }
			if (ReadControlDown(binding.right, padIndex, mouse)) { v.x += 1.0f; }
			if (ReadControlDown(binding.left, padIndex, mouse)) { v.x -= 1.0f; }
```

## 手順 3. `PlayerInputSystem` に「押し始めた所」を覚えさせる
**`project/EwanEngine/ECS/Input/InputSystems.h`**

### 3-a. include
置き換え前:
```cpp
#pragma once
#include "ECS/ISystem.h"
```
置き換え後:
```cpp
#pragma once
#include <array>

#include "ECS/ISystem.h"
#include "InputMap.h"
```

### 3-b. クラス
置き換え前:
```cpp
	/// <summary>キーボードとパッドを読んで、同じエンティティの InputCommand の source に書きます</summary>
	class PlayerInputSystem : public ISystem {
	public:
		void Update(World& world) override;
	};
```
置き換え後:
```cpp
	/// <summary>キーボード・パッド・マウスを読んで、同じエンティティの InputCommand の source に書きます</summary>
	class PlayerInputSystem : public ISystem {
	public:
		void Update(World& world) override;

	private:
		/// <summary>マウスのボタンのうち、ゲームの絵の上で押し始めた物だけを mouseHeld_ に残す（パネルを押しても撃たないように）</summary>
		void UpdateMouseButtons();

		/// <summary>前の更新で押していたか（押し始めを見つけるため。生の値）</summary>
		std::array<bool, 3> mouseWasDown_{};
		/// <summary>ゲームに渡す値。押し始めが絵の上なら、外へ出ても離すまで true</summary>
		MouseButtons mouseHeld_;
	};
```

**`project/EwanEngine/ECS/Input/InputSystems.cpp`**

### 3-c. include
置き換え前:
```cpp
#include "Framework/Application.h"
#include "Input/Input.h"
```
置き換え後:
```cpp
#include "Framework/Application.h"
#include "Framework/LaunchOptions.h"
#include "Input/Input.h"
```

### 3-d. `Update` の頭（見出しが2行に重なっている所も直る）
置き換え前:
```cpp
	// ===== キーとパッドを読んで source に書く =====
		// ===== キーとパッドとマウスを読んで source に書く =====
	void PlayerInputSystem::Update(World& world) {
		// エディタが割り当てを
```
置き換え後:
```cpp
	// ===== マウスのボタンを、絵の上で押し始めた物だけにする =====
	void PlayerInputSystem::UpdateMouseButtons() {
		// Debug ビューの左クリックは物を選ぶ・右ボタンは飛ぶ。押して決めるのを待つ間もエディタの物
		const bool forGame = !EditorView::IsDebug() && !EditorView::IsCapturingInput();
		float u = 0.0f;
		float v = 0.0f;
		const bool onGame = forGame && GetGameViewCursor(u, v);
		for (size_t i = 0; i < mouseWasDown_.size(); ++i) {
			const bool down = Input::GetInstance()->PushMouseButton(static_cast<int>(i));
			if (!down || !forGame) {
				mouseHeld_.down[i] = false;
			} else if (!mouseWasDown_[i]) {
				// 見るのは押し始めだけ。絵の上で押し始めたら、外へ出ても離すまで続ける
				mouseHeld_.down[i] = onGame;
			}
			mouseWasDown_[i] = down;
		}
	}

	// ===== キーとパッドとマウスを読んで source に書く =====
	void PlayerInputSystem::Update(World& world) {
		// 台本（-test）の間は OS の入力を読まない（窓の上にあるユーザーのマウスやキーで、結果が変わらないように。入力は input.press）
		if (!GetLaunchOptions().test.empty()) { return; }
		// 下で戻るときも、押している間の記憶は進めておく（戻ってきたときに「押し始めた」と間違えない）
		UpdateMouseButtons();
		// エディタが割り当てを
```

### 3-e. 読む所（2か所）
置き換え前:
```cpp
							const Vector2 v = ReadAxis2(binding, player.pad);
```
置き換え後:
```cpp
							const Vector2 v = ReadAxis2(binding, player.pad, &mouseHeld_);
```
置き換え前:
```cpp
							source.down = source.down || ReadButton(binding, player.pad);
```
置き換え後:
```cpp
							source.down = source.down || ReadButton(binding, player.pad, &mouseHeld_);
```

### 3-f. ついでに、② で崩れた所を戻す
置き換え前（InputCommand の見出しが消えている）:
```cpp


	// ===== source から判定を作る =====
```
置き換え後:
```cpp

	//=============================================================================
	// InputCommand システム
	//=============================================================================


	// ===== source から判定を作る =====
```
CommandMove の所の**空の `namespace { }` を消す**:
置き換え前:
```cpp
	namespace {
		
	}

	// ===== 2軸の入力で地面の上を動かす =====
```
置き換え後:
```cpp
	// ===== 2軸の入力で地面の上を動かす =====
```

## 手順 4. Input Map Editor の一覧から足せるようにする
**`project/EwanEngine/ECS/Input/InputMapEditor.cpp`**

② で「+ スティック」に付けた右クリックの一覧を、「+ キー / ボタン」にも付ける。同じ物を2つ書かないよう、ラムダにまとめる。

### 4-a. 足す所
置き換え前:
```cpp
		// --- 足す（押して決める） ---
		if (def.type == InputActionType::Button) {
			if (ImGui::Button("+ キー / ボタン")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、キーかパッドのボタン・トリガーを押します");
		} else {
			if (ImGui::Button("+ スティック")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、スティックを大きく倒します。右クリック: 一覧から足す（マウスの狙い Mouse.Aim はこちらから）");
			// 右クリック: 一覧から選んで足す（押して決めるでは拾わない Mouse.Aim や、手元に無いパッドのスティック）
			if (ImGui::BeginPopupContextItem("##addstick")) {
				ImGui::TextDisabled("スティック・マウスの狙い");
				for (const std::string& candidate : ControlNames()){
					const InputControl c = FindControl(candidate);
					if (!IsAxisControl(c)) { continue; }
					if (ImGui::Selectable(candidate.c_str())) {
						CancelCapture();
						ApplyControl(index, -1, -1, c);
					}
				}
				ImGui::EndPopup();
			}
			ImGui::SameLine();
```
置き換え後:
```cpp
		// --- 足す（押して決める） ---
		// 右クリック: 一覧から選んで足す（押して決めるでは拾わないマウスや、手元に無いパッドの物）。直前に置いたボタンに付く
		auto addFromList = [&](const char* popup, const char* title, bool axis) {
			if (!ImGui::BeginPopupContextItem(popup)) { return; }
			ImGui::TextDisabled("%s", title);
			for (const std::string& candidate : ControlNames()) {
				const InputControl c = FindControl(candidate);
				if (IsAxisControl(c) != axis) { continue; }
				if (ImGui::Selectable(candidate.c_str())) {
					CancelCapture();
					ApplyControl(index, -1, -1, c);
				}
			}
			ImGui::EndPopup();
			};
		if (def.type == InputActionType::Button) {
			if (ImGui::Button("+ キー / ボタン")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、キーかパッドのボタン・トリガーを押します。右クリック: 一覧から足す（マウスのボタンはこちらから）");
			addFromList("##addbutton", "キー・パッド・マウスのボタン", false);
		} else {
			if (ImGui::Button("+ スティック")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、スティックを大きく倒します。右クリック: 一覧から足す（マウスの狙い Mouse.Aim はこちらから）");
			addFromList("##addstick", "スティック・マウスの狙い", true);
			ImGui::SameLine();
```

### 4-b. 札の右クリックの見出し
置き換え前:
```cpp
			ImGui::TextDisabled("%s", sticks ? "スティック・マウスの狙い" : "キー・パッドのボタン・トリガー");
```
置き換え後:
```cpp
			ImGui::TextDisabled("%s", sticks ? "スティック・マウスの狙い" : "キー・パッド・マウスのボタン");
```

## 手順 5. `Fire` に `Mouse.Left` を足す
ビルドして Debug でエディタを開き、**Game → Input Map Editor** で `shooter.json` の `Fire` を選び、「+ キー / ボタン」を**右クリック** → `Mouse.Left`。

手で書くなら **`Games/Sandbox/resources/input/shooter.json`**:
置き換え前:
```json
      "bindings": [ "Pad.RT", "Key.J" ]
```
置き換え後:
```json
      "bindings": [ "Pad.RT", "Key.J", "Mouse.Left" ]
```
> 名前を足す前の exe（Development・Release は 11/21 のまま）で開くと `unknown control: Mouse.Aim` / `Mouse.Left` の問題が出る。**3つの構成ともビルドしてから**使う。

---

## 軽い解説
- **なぜ `Trigger`（押した瞬間）ではなく「前の更新で押していたか」を自分で覚えるのか。** 途中で戻る所（Debug ビューなど）があっても、記憶を毎回進めておけば「戻ってきたら押し始めに見えた」が起きない。
- **なぜ C# を変えなくてよいのか。** `Shooter` が読むのは `Fire` の `Down` だけで、どの機械から来たかは `PlayerInput` で消えている。割り当てに1つ足しただけで左クリックで撃てるのは、入力を3段に分けてあるから。

## 気をつけること
- **UI のボタンを押したクリックも `Fire` に届く。** 今の `AL4_2_battle` には UI が無いので起きない。メニューを足すときは、開いている間 `PlayerInput` の `enabled` を false にする。
- 右クリックを割り当てるとき、ゲームの絵の上では使える（Debug ビューで飛ぶのとはぶつからない）。

## 確かめ方
1. ビルド（**Debug・Development・Release の3つとも**）:
   ```
   "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
   ```
2. 自動テスト（`Games/Sandbox` で）: `EwanEditor.exe -game Sandbox -test resources/tests` が全部通る。Debug では `-test resources/tests/editor` も（Input Map Editor を触ったため）。
3. 窓口: `node project/tools/ewan/ewanctl.mjs inputmap.list` に `Mouse.Left`・`Mouse.Right`・`Mouse.Middle` がある。
4. 手で触る（ここはユーザー。マウスは台本では押せない）:
   - 再生して、絵の上の左クリックを押しっぱなしで撃ち続ける。離すと止まる。
   - 押したまま絵の外へ出ても、離すまで撃つ。
   - Inspector の欄を押しても、欄をドラッグして絵の上へ来ても、**撃たない**。
   - Debug ビュー（Tab）で物をクリックして選んでも、撃たない。

## 手引き・文書の直し
- `docs/guide/06_input.md`: 「マウス: `Mouse.Aim`（2軸）・`Mouse.Left` / `Right` / `Middle`（ボタン。ゲームの絵の上で押し始めた物だけ）」。「エディタで直す」に「マウスは押して決めるでは拾わない。「+」か札を右クリックして一覧から」。章の頭の日付を直し、`node project/tools/guide/build.mjs`。（② の直しがまだなので、一緒に）
- `docs/design/input_map_editor.md`: 「気をつけること」の `Mouse.*` の行を「`Mouse.*` は押して決めるでは拾わない（札を押すのも左クリックなので）。一覧から選ぶ。2軸の側かは `IsAxisControl`」に。
- `project/EwanEngine/ECS/CLAUDE.md` の「入力」に1行: 「マウスのボタンは、ゲームの絵の上で押し始めた物だけを渡す（`PlayerInputSystem` が覚える）。`Mouse.Aim` は `ReadAxis2` では 0 で、`PlayerInputSystem` が埋める。**台本（`-test`）の間、`PlayerInput` は OS の入力を読まない**」。
- `docs/design/tests.md`: 「書くときのこつ」の「頭で `PlayerInput` の `enabled` を false にする」の行を消し、「台本の間は、UI は OS のマウス・キー・パッドを読まない」の行を「**UI と `PlayerInput` は**」に直す。`shooter_aim`・`shooter_fire` の頭の `PlayerInput` を切る行は、残っていても害は無い。
- `docs/history.md` に1行: 「2026-11-xx: マウスの狙い（`Mouse.Aim`）とボタン（`Mouse.Left` など。ゲームの絵の上で押し始めた物だけ）を割り当てに書ける。台本の間 `PlayerInput` は OS の入力を読まない」。
