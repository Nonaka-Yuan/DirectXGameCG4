# Input Map Editor ③ 今のシーンが使う割り当てを開く

**エンジンの C++** だけを直す。新しいファイルは台本1つ。`input_editor_1_library.md`・`input_editor_2_window.md` の続き。

## 何が困ったか
Input Map Editor は、エディタを起動してから最初に開くと**必ず `default.json`** を出す。今のシーンが `shooter.json` を使っていても同じ。
変えるとすぐ保存されるので、気づかずに**ほかのシーンの割り当て**を書き換えてしまう（2026-11-23 と 24 に2回、`AL4_2_battle` の割り当てを直すつもりで `default.json` が変わった。ほかのシーンのテストも落ちた）。

## 作る物
1. 窓を出したとき、**今のシーンが使っているファイル**を開く。
2. 違うファイルを開いている間は、赤い文字で知らせ、**「それを開く」** ボタンで移れる。

---

## 何を・なぜ（設計の要点）

### 1. 「今のシーンが使うファイル」の決め方
`PlayerInput` が付いた物の `InputCommand` の `map`。無ければ、最初の `InputCommand` の `map`。どちらも無ければ空。
`PlayerInput` を先に見るのは、エディタで直したいのは**人が触る割り当て**だから（敵の AI も `InputCommand` を持つ）。

### 2. 止めている間も知る必要がある
エディタはふつう再生を止めて使う。`InputCommand` システムは止めている間は回らないので、「システムが最後に読んだ表」では分からない。**シーンの部品を直接見る**（`EcsScene`）。

### 3. 伝える道は `IScene` の仮想関数
Input Map Editor はシーンをまたいで残るように `DataDrivenGame` が持ち、シーンの中身（`World`）を知らない。知らせる道の候補は2つ。
- エディタに `World` を渡す: 入力の窓が ECS の中身に触れ、シーンの切り替えで指す先が変わる。
- **シーンに聞く**: `IScene` に「使っている割り当ては？」を足し、`SceneManager` がいちばん上のシーンへ取り次ぐ。

後のほうにする。`GameViewOverlayWantsMouse` や `RunAfterSaveCheck` と同じ形で、エディタは「文字を1つ返す関数」を貰うだけになる（シーンも World も知らない）。

### 4. 開き直すのは「シーンの使うファイルが変わったとき」だけ
窓を出すたびに開き直すと、**わざと別のファイルを選んで閉じた**人が、また出すたびに戻されて困る。窓を出したときのシーンのファイルを覚えておき、**前に出したときと違うときだけ**開き直す。
窓を出したままシーンを移ったときは、直している最中に中身が入れ替わると危ないので、**自動では移らず、赤い知らせで気づけるようにする**。

---

## 手順 1. シーンに聞けるようにする

### 1-a. `project/EwanEngine/Scene/IScene.h`
置き換え前:
```cpp
		virtual void RunAfterSaveCheck(const std::string& what, std::function<void()> action) { (void)what; action(); }
```
置き換え後:
```cpp
		virtual void RunAfterSaveCheck(const std::string& what, std::function<void()> action) { (void)what; action(); }

		/// <summary>人が触る入力の割り当て（"resources/input/default.json"）。無ければ空。Input Map Editor が、初めに開くファイルを決めるのに使う</summary>
		virtual std::string GetPlayerInputMap() { return {}; }
```

### 1-b. `project/EwanEngine/Scene/SceneManager.h`
置き換え前:
```cpp
		/// <summary>いちばん上のシーンの RunAfterSaveCheck（シーンが無ければすぐ）</summary>
```
置き換え後:
```cpp
		/// <summary>いちばん上のシーンの GetPlayerInputMap（シーンが無ければ空）</summary>
		std::string GetPlayerInputMap() const { return stack_.empty() ? std::string() : stack_.back()->GetPlayerInputMap(); }
		/// <summary>いちばん上のシーンの RunAfterSaveCheck（シーンが無ければすぐ）</summary>
```

### 1-c. `project/EwanEngine/ECS/EcsScene.h`
置き換え前:
```cpp
		void RunAfterSaveCheck(const std::string& what, std::function<void()> action) override;
```
置き換え後:
```cpp
		void RunAfterSaveCheck(const std::string& what, std::function<void()> action) override;
		std::string GetPlayerInputMap() override;
```

### 1-d. `project/EwanEngine/ECS/EcsScene.cpp`
include を足す。置き換え前:
```cpp
#include "Systems.h"
#include "UI/UISystem.h"
```
置き換え後:
```cpp
#include "Systems.h"
#include "Input/InputComponents.h"
#include "UI/UISystem.h"
```
関数を足す。置き換え前:
```cpp
	// ===== メニューバー =====
	void EcsScene::DrawMainMenu() {
		menu_.DrawMainMenu(MenuContext());
	}
```
置き換え後:
```cpp
	// ===== 人が触る入力の割り当て =====
	std::string EcsScene::GetPlayerInputMap() {
		// 止めている間は入力のシステムが回らないので、部品を直接見る。敵の AI も InputCommand を持つので、PlayerInput の付いた物を先に
		std::string player;
		std::string any;
		world_.ForEach<InputCommandComponent>([&](Entity& entity, InputCommandComponent& command) {
			if (any.empty()) { any = command.map; }
			if (player.empty() && entity.Has<PlayerInputComponent>()) { player = command.map; }
		});
		return player.empty() ? any : player;
	}

	// ===== メニューバー =====
	void EcsScene::DrawMainMenu() {
		menu_.DrawMainMenu(MenuContext());
	}
```

### 1-e. `project/EwanEngine/Framework/DataDrivenGame.cpp`
置き換え前:
```cpp
		inputEditor_ = std::make_unique<InputMapEditor>();
```
置き換え後:
```cpp
		// どのファイルを開くかを決められるよう、今のシーンが使う割り当てを聞く道を渡す（シーンは切り替わるので、そのつど聞く）
		inputEditor_ = std::make_unique<InputMapEditor>([this] { return scenes_.GetPlayerInputMap(); });
```

## 手順 2. エディタがそれを使う

### 2-a. `project/EwanEngine/ECS/Input/InputMapEditor.h`
include。置き換え前:
```cpp
#include <array>
#include <map>
```
置き換え後:
```cpp
#include <array>
#include <functional>
#include <map>
```
作る所。置き換え前:
```cpp
		InputMapEditor();
		~InputMapEditor();
```
置き換え後:
```cpp
		/// <param name="sceneMap">今のシーンで人が触る割り当てのパスを返す（無ければ空）</param>
		explicit InputMapEditor(std::function<std::string()> sceneMap);
		~InputMapEditor();
```
`Show` の説明。置き換え前:
```cpp
		/// <summary>出す・隠す。出すときにファイルの一覧を読み、初めてなら default.json を開く</summary>
```
置き換え後:
```cpp
		/// <summary>出す・隠す。出すときにファイルの一覧を読み、今のシーンが使うファイルが前に出したときと違えば、それを開く</summary>
```
開く所。置き換え前:
```cpp
		/// <summary>ファイルを開く（直しかけは先に保存する）</summary>
		void Open(const std::string& path);
```
置き換え後:
```cpp
		/// <summary>ファイルを開く（直しかけは先に保存する）</summary>
		void Open(const std::string& path);
		/// <summary>今のシーンの割り当て → default.json → 一覧の最初、の順であるものを開く</summary>
		void OpenForScene(const std::string& sceneMap);
		/// <summary>ファイルの一覧にあるか</summary>
		bool IsListed(const std::string& path) const;
```
覚える値。置き換え前:
```cpp
		/// <summary>resources/input の一覧（窓を出したとき・作ったときに読む）</summary>
		std::vector<std::string> files_;
```
置き換え後:
```cpp
		/// <summary>resources/input の一覧（窓を出したとき・作ったときに読む）</summary>
		std::vector<std::string> files_;
		/// <summary>今のシーンで人が触る割り当てを聞く</summary>
		std::function<std::string()> sceneMap_;
		/// <summary>前に窓を出したときの、シーンの割り当て（変わったら開き直す。わざと選んだファイルを、出すたびに戻さないように）</summary>
		std::string shownForMap_;
```

### 2-b. `project/EwanEngine/ECS/Input/InputMapEditor.cpp`
作る所。置き換え前:
```cpp
	InputMapEditor::InputMapEditor() {
```
置き換え後:
```cpp
	InputMapEditor::InputMapEditor(std::function<std::string()> sceneMap) : sceneMap_(std::move(sceneMap)) {
```
`std::move` のための include。置き換え前:
```cpp
#include <stdexcept>

#include "InputMapLibrary.h"
```
置き換え後:
```cpp
#include <stdexcept>
#include <utility>

#include "InputMapLibrary.h"
```
`Show` の中。置き換え前:
```cpp
			files_ = InputMapLibrary::ListFiles();
			if (path_.empty() && !files_.empty()) {
				// 初めは default.json（無ければ一覧の最初）
				const std::string defaultPath = std::string(InputMapLibrary::kDirectory) + "/default.json";
				const auto it = std::find(files_.begin(), files_.end(), defaultPath);
				Open(it != files_.end() ? *it : files_.front());
			}
		}
```
置き換え後:
```cpp
			files_ = InputMapLibrary::ListFiles();
			// 今のシーンが使うファイルが、前に出したときと違えば開き直す（変わったらすぐ保存するので、違うファイルを直してしまわないように）
			const std::string sceneMap = sceneMap_();
			if (path_.empty() || sceneMap != shownForMap_) { OpenForScene(sceneMap); }
			shownForMap_ = sceneMap;
		}
```
`Open` の前に関数を足す。置き換え前:
```cpp
	// ===== ファイルを開く =====
	void InputMapEditor::Open(const std::string& path) {
```
置き換え後:
```cpp
	// ===== 一覧にあるか =====
	bool InputMapEditor::IsListed(const std::string& path) const {
		return std::find(files_.begin(), files_.end(), path) != files_.end();
	}

	// ===== 今のシーンに合うファイルを開く =====
	void InputMapEditor::OpenForScene(const std::string& sceneMap) {
		if (files_.empty()) { return; }
		const std::string defaultPath = std::string(InputMapLibrary::kDirectory) + "/default.json";
		Open(IsListed(sceneMap) ? sceneMap : IsListed(defaultPath) ? defaultPath : files_.front());
	}

	// ===== ファイルを開く =====
	void InputMapEditor::Open(const std::string& path) {
```
窓口の答えに足す。置き換え前:
```cpp
			{ "file", path_ },
			{ "readable", readable_ },
```
置き換え後:
```cpp
			{ "file", path_ },
			{ "sceneMap", sceneMap_() },
			{ "readable", readable_ },
```
上の帯の最後に知らせを足す。置き換え前:
```cpp
		ImGui::TextDisabled("札を押してキーかパッドを押すと決まります（右クリック: 一覧から選ぶ）。変えるとすぐ保存し、再生中もすぐ効きます");
	}
```
置き換え後:
```cpp
		ImGui::TextDisabled("札を押してキーかパッドを押すと決まります（右クリック: 一覧から選ぶ）。変えるとすぐ保存し、再生中もすぐ効きます");

		// --- 今のシーンが使っていないファイルを開いているとき ---
		const std::string sceneMap = sceneMap_();
		if (!sceneMap.empty() && sceneMap != path_) {
			ImGui::TextColored(kWarnColor, "今のシーンは %s を使っています。ここで直しても、今のシーンには効きません", sceneMap.c_str());
			if (IsListed(sceneMap)) {
				ImGui::SameLine();
				if (ImGui::SmallButton("それを開く")) { Open(sceneMap); }
			}
		}
	}
```

## 手順 3. 自動テストの台本（エディタ用）を足す
**新しいファイル** `Games/Sandbox/resources/tests/editor/input_map_editor_scene.json`:

```json
{
  "description": "Input Map Editor: 出すと今のシーンが使う割り当てを開く・わざと選んだファイルは、同じシーンで出し直しても戻さない・別のシーンで出すとそのシーンの物に替わる",
  "scene": "AL4_2_battle",
  "steps": [
    { "log": "this scene's player uses shooter.json" },
    { "do": "inputmap.editor", "args": { "visible": false } },
    { "do": "inputmap.editor", "args": { "visible": true } },
    { "expect": "inputmap.editor.state", "at": "sceneMap", "equals": "resources/input/shooter.json" },
    { "expect": "inputmap.editor.state", "at": "file", "equals": "resources/input/shooter.json" },
    { "expect": "inputmap.editor.state", "at": "actions", "contains": "Dodge" },

    { "log": "a file chosen on purpose stays when the window is closed and opened in the same scene (the warning shows)" },
    { "do": "inputmap.editor", "args": { "file": "resources/input/test_rebind.json" } },
    { "wait": 0.0333 },
    { "do": "screenshot", "args": { "path": "logs/tests/input_map_editor_scene.png", "editor": true } },
    { "do": "inputmap.editor", "args": { "visible": false } },
    { "do": "inputmap.editor", "args": { "visible": true } },
    { "expect": "inputmap.editor.state", "at": "file", "equals": "resources/input/test_rebind.json" },
    { "expect": "inputmap.editor.state", "at": "sceneMap", "equals": "resources/input/shooter.json" },
    { "do": "inputmap.editor", "args": { "visible": false } },

    { "log": "another scene: opening the window shows that scene's map" },
    { "do": "scene.open", "args": { "name": "main" } },
    { "wait": 0.5 },
    { "do": "inputmap.editor", "args": { "visible": true } },
    { "expect": "inputmap.editor.state", "at": "sceneMap", "equals": "resources/input/default.json" },
    { "expect": "inputmap.editor.state", "at": "file", "equals": "resources/input/default.json" },
    { "expect": "inputmap.editor.state", "at": "unsaved", "equals": false },
    { "do": "inputmap.editor", "args": { "visible": false } }
  ]
}
```
頭で一度隠すのは、窓が出たままだと「出したとき」の道を通らないため（前の台本の続きで流れても同じ結果にする）。

---

## 軽い解説
- **`std::function<std::string()>` を渡す**のは「必要になったら聞く」ため。文字を渡すと、シーンを替えた後に古いままになる。
- **`GetPlayerInputMap` が `const` でない**のは、`World::ForEach` が書き換えもできる道で、const 版が無いため（`SceneManager` 側は const でよい。持っているのは `unique_ptr` で、指す先は const にならない）。
- **`Save` に手を付けていない**: 直す所は「どれを開くか」だけ。「変えたらすぐ保存・元に戻すは git」の決まりは変えていない。

## 確かめ方
1. ビルド（Debug・Development・Release の3つ。`IScene.h` を直すので、全部コンパイルし直しになる）。
2. `Games/Sandbox` で `EwanEditor.exe -game Sandbox -test resources/tests`（Debug）と `-test resources/tests/editor`（Debug）。
3. 起動テスト（終了コード 0）。
4. 手で触る（ここはユーザー）: `AL4_2_battle` で Game → Input Map Editor を出すと `shooter.json` が開く・ファイルの欄で `default.json` を選ぶと赤い知らせが出て「それを開く」で戻れる。

## 手引き・文書の直し
- `docs/guide/06_input.md` の「エディタで直す」の最初の行の下に: 「出すと**今のシーンのプレイヤーが使っているファイル**が開く。別のファイルを開いている間は赤い文字で知らせ、『それを開く』で戻れる」。章の頭の日付を直し、`node project/tools/guide/build.mjs`。
- `docs/design/input_map_editor.md` の「決まり」に: 「**窓を出すと、今のシーンで人が触る割り当て（`PlayerInput` の付いた物の `map`）を開く。** シーンには `IScene::GetPlayerInputMap` で聞く（エディタは World を知らない）。開き直すのはシーンのファイルが前に出したときと変わったときだけで、出している間は自動で替えない（赤い知らせだけ）」。
- `docs/design/remote_console.md` の `inputmap.editor.state` の行に `sceneMap`（今のシーンが使うファイル）を足す。
- `docs/design/tests.md` の、エディタの台本の行（`effect_editor`・`input_map_editor`）に `input_map_editor_scene` を足す。
- `docs/history.md` に1行: 「2026-11-xx: Input Map Editor が今のシーンの割り当てを開く（`default.json` を誤って直していたため。違うファイルの間は赤い文字で知らせる。ユーザーと決めた）」。
