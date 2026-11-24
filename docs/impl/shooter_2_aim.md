# 全方位シューティングのプレイヤー ② エイム（右スティック／マウス）

場所: `Games/Sandbox` のシーン `AL4_2_battle`。① が済んでいること（`player` が `resources/input/shooter.json` を使い、そこに `Aim`（`Pad.RightStick`）がある）。

この回は **エンジンの C++ に「マウスの狙い」を足し**、**C# で狙う向きへ体を向ける**。

## 決めたこと（2026-11-09 にユーザーと決めた）
- 右スティックとマウスの両方で狙える。**両方を触ったら、最後に触った方を使う。**
- 狙いを入れていないときは、**最後に狙った向きのまま。**

---

## 何を・なぜ（設計の要点）

### 1. マウスも「2軸の割り当て」の1つにする（`Mouse.Aim`）
割り当ての表にこう書けるようにする:
```json
"Aim": { "type": "axis2", "bindings": [ "Pad.RightStick", "Mouse.Aim" ] }
```
`Mouse.Aim` の値は「**プレイヤーから、カーソルの下の地面への向き**」を、**スティックと同じ形（カメラから見た2軸・長さ1）** に直したもの。

なぜこの形か:
- **使う側（C#）が、右スティックかマウスかを知らずに済む。** `Input("Aim").Axis` を読むだけ。決まり「AI も人も `InputCommand` だけを出す」のまま、AI が `SetInput("Aim", …)` で狙うのも同じ道になる。
- カーソルの「画面の位置」をそのまま C# に渡す形（Unity の `Input.mousePosition`）にすると、スクリプトごとに「画面 → 地面」の計算を書くことになり、スティックとの切り替えもスクリプトの仕事になる。それを入力元（`PlayerInput`）の1か所に閉じ込める。

### 2. マウスの値を作るのは `PlayerInput`（`ReadAxis2` ではない）
「プレイヤーからの向き」なので、**プレイヤーの位置**が要る。`ReadAxis2(binding, pad)` は割り当てだけを見る関数で、エンティティを知らない。
そこで `ReadAxis2` は `Mouse.Aim` に 0 を返し、エンティティを持っている `PlayerInputSystem` がマウスの分を埋める。

カーソルの下の地面は、エディタのクリックで物を選ぶのと同じ道具で求める:
- `GetGameViewCursor(u, v)`（`Framework/Application.h`）: ゲームの絵の上のカーソルの位置（0〜1）。Debug では、絵の上に居ないとき（パネルの上など）は false。
- `EditorView::ScreenRay(u, v, …)`: その点から出る光線。**最後に描いたカメラ**の行列から作る。
- 光線を「プレイヤーの高さの水平な面」に当てた点が狙う先。

> **最後に描いたカメラを使ってよいのか**（「ロジックを描画に依存させない」との関係）
> マウスの狙いは「人が画面で見ている所」を指す入力なので、人が見ている絵（＝最後に描いたカメラ）で解くのが正しい。Debug ビューの自由なカメラで見ていても、カーソルの下の地面を指す。
> 一方、2軸に直すときの「カメラの右と前」は、`CommandMove` と同じゲームのカメラ（`CameraRig::Used`）を使う。C# も同じゲームのカメラ（`Camera.Forward`）で2軸を地面の向きへ戻すので、行きと帰りで打ち消し合い、**どちらのカメラで見ていても、地面の上の向きは合う。**
> ゲームを進めるロジック（C#）は描画を知らないまま。描画を見るのは入力元だけで、これは人の目と同じ立場。

### 3. 「最後に触った方」は `PlayerInput` が覚える
- マウスを動かした（`Input::GetMouseMove` が 0 でない）→ マウスを使う。
- 同じ操作のほかの割り当て（右スティック・キー）に値が入った → マウスをやめる。同じ更新で両方なら**スティックが勝つ**（倒している間はスティック）。
- 覚えるのは `PlayerInputComponent` の `runtime`（保存しない）。

### 4. 押して決める（Input Map Editor）では拾わない
マウスは「+ スティック」を押すためにも動かすので、動かしたら決まる、にすると押した直後に必ずマウスに決まってしまう。**`Mouse.Aim` は右クリックの一覧から選ぶ**だけにする。今は「ある札を右クリックして替える」一覧しか無いので、**「+ スティック」を右クリックして一覧から足す**入口も作る。
「2軸の1つぶんとして読める物か」を1つの関数 `IsAxisControl`（スティックかマウスの狙い）にまとめ、警告・札の一覧・足す一覧・押して決めるの4か所がそれを使う。

### 5. 向くのは C#（`AimFacing`）
- `Aim` に値があれば、その向きへ Y 軸回りに回す。無ければ何もしない（＝最後の向きのまま）。
- `CommandMove` の `faceMove` を false にする（進む向きを向く、と取り合わないように）。
- `Shooter` は `Transform.Forward` に撃つので、向きを変えるだけで狙った方へ撃つ。

---

## 手順 1. 読む物の種類に `MouseAim` を足す
**`project/EwanEngine/ECS/Input/InputMap.h`** の `InputControl`。

置き換え前:
```cpp
	struct InputControl {
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右</summary>
		int code = 0;
```
置き換え後:
```cpp
	struct InputControl {
		/// <summary>
		/// MouseAim: プレイヤーからカーソルの下の地面への向き（2軸）。エンティティの位置が要るので、値は PlayerInput が作る
		/// （ReadAxis2 は 0 を返す）
		/// </summary>
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick, MouseAim } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右、MouseAim: 0</summary>
		int code = 0;
```

同じファイルの「名前と読む物」の `ControlNames()` の宣言の**すぐ下**に足す:
```cpp
	/// <summary>2軸の1つぶんとして読める物か（スティックとマウスの狙い）。上下左右の4つに入れる物（キー・ボタン）は false</summary>
	bool IsAxisControl(const InputControl& control);
```

## 手順 2. 表に `Mouse.Aim` を載せる・判定を直す
**`project/EwanEngine/ECS/Input/InputMap.cpp`**

### 2-a. `ControlTable()` の最後（`t["Pad.RightStick"] = …;` の下、`return t;` の前）に足す
```cpp
				// --- マウス（値は PlayerInput が作る。押して決めるでは拾わず、一覧から選ぶ） ---
				t["Mouse.Aim"] = { K::MouseAim, 0 };
```
これで `FindControl`・`ControlName`・`ControlNames`（エディタの一覧・窓口の `inputmap.list`）に自動で載る。

### 2-b. `ControlName` の下に `IsAxisControl` の中身を足す
```cpp
	// ===== 2軸の1つぶんとして読める物か =====
	bool IsAxisControl(const InputControl& control) {
		return control.kind == InputControl::Kind::PadStick || control.kind == InputControl::Kind::MouseAim;
	}
```

### 2-c. `FindTriggeredControl` の判定を置き換える
置き換え前:
```cpp
			if ((control.kind == InputControl::Kind::PadStick) != sticks) { continue; }
```
置き換え後:
```cpp
			// マウスの狙いも2軸の側に入るが、ReadControlTriggered は false を返すので押して決めるでは拾わない
			// （「+ スティック」を押すためにマウスを動かすので、拾うと必ずマウスに決まってしまう）
			if (IsAxisControl(control) != sticks) { continue; }
```
`ReadControlTriggered` の `switch` は `MouseAim` を書いていないので `default: return false;` に落ちる。`ReadControlDown` も同じ（ボタンとしては押せない）。

### 2-d. `ReadAxis2` の頭のコメントに1行足す（中身は変えない）
`// ===== 割り当て1つを2軸として読む =====` の下に:
```cpp
	// Mouse.Aim はここでは 0（プレイヤーの位置が要るので PlayerInputSystem が埋める）
```

## 手順 3. Input Map Editor をマウスに対応させる
**`project/EwanEngine/ECS/Input/InputMapEditor.cpp`** の3か所（3-b は足す所）。

### 3-a. 2軸の警告（`DrawChip(index, b, -1);` の下）
置き換え前:
```cpp
				if (def.type == InputActionType::Axis2 && binding.control.kind != InputControl::Kind::PadStick) {
```
置き換え後:
```cpp
				if (def.type == InputActionType::Axis2 && !IsAxisControl(binding.control)) {
```
同じ所の警告の文も直す:
```cpp
					ImGui::TextColored(kWarnColor, "axis2 ではスティック・マウスの狙い・上下左右の4つだけが読まれます");
```

### 3-b. 「+ スティック」を右クリックして一覧から足せるようにする
今は、一覧から選べるのは**ある札を右クリックして替える**ときだけ。マウスは押して決めるでは拾わないので、札が1つも無い所から `Mouse.Aim` を足す道が要る。「+ スティック」のボタンに右クリックの一覧を付ける（`ApplyControl` は `binding` に -1 を渡すと新しい割り当てを足す）。

置き換え前:
```cpp
			if (ImGui::Button("+ スティック")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、スティックを大きく倒します");
```
置き換え後:
```cpp
			if (ImGui::Button("+ スティック")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、スティックを大きく倒します。右クリック: 一覧から足す（マウスの狙い Mouse.Aim はこちらから）");
			// 右クリック: 一覧から選んで足す（押して決めるでは拾わない Mouse.Aim や、手元に無いパッドのスティック）
			if (ImGui::BeginPopupContextItem("##addStick")) {
				ImGui::TextDisabled("スティック・マウスの狙い");
				for (const std::string& candidate : ControlNames()) {
					const InputControl c = FindControl(candidate);
					if (!IsAxisControl(c)) { continue; }
					if (ImGui::Selectable(candidate.c_str())) {
						CancelCapture();
						ApplyControl(index, -1, -1, c);
					}
				}
				ImGui::EndPopup();
			}
```
- 足すのは割り当ての並びの最後。消す（x）と同じく、変えたらすぐ保存される（`changed_` を `ApplyControl` が立てる）。
- `CancelCapture()` は、左クリックで待ち始めてから右クリックしたときのため（待ったまま足すと、次に押した物で上書きされる）。

### 3-c. 右クリックの一覧
置き換え前:
```cpp
			ImGui::TextDisabled("%s", sticks ? "スティック" : "キー・パッドのボタン・トリガー");
			for (const std::string& candidate : ControlNames()) {
				const InputControl c = FindControl(candidate);
				if ((c.kind == InputControl::Kind::PadStick) != sticks) { continue; }
```
置き換え後:
```cpp
			ImGui::TextDisabled("%s", sticks ? "スティック・マウスの狙い" : "キー・パッドのボタン・トリガー");
			for (const std::string& candidate : ControlNames()) {
				const InputControl c = FindControl(candidate);
				if (IsAxisControl(c) != sticks) { continue; }
```

## 手順 4. `PlayerInput` に「最後に触ったのはマウスか」を持たせる
**`project/EwanEngine/ECS/Input/InputComponents.h`** の `PlayerInputComponent`。

置き換え前:
```cpp
		int pad = 0;
		bool enabled = true;

		void Load(const nlohmann::json& json) override;
```
置き換え後:
```cpp
		int pad = 0;
		bool enabled = true;

		struct Runtime {
			/// <summary>
			/// 狙い（Mouse.Aim のある2軸）に、最後に触ったのがマウスか。マウスを動かすと true、
			/// 同じ操作のほかの割り当て（スティック・キー）に値が入ると false。保存しない
			/// </summary>
			bool usingMouse = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
```

**`project/EwanEngine/ECS/Input/InputComponents.cpp`** の `PlayerInputComponent::Inspect()`。`EditorLabels::Help("enabled");` の下（`#endif` の前）に足す:
```cpp
		ImGui::TextDisabled("狙い: %s", runtime.usingMouse ? "マウス" : "スティック・キー");
```

## 手順 5. `PlayerInputSystem` でマウスの狙いを埋める
**`project/EwanEngine/ECS/Input/InputSystems.cpp`**

### 5-a. include を足す
`#include "ECS/World.h"` の下に:
```cpp
#include "Framework/Application.h"
#include "Input/Input.h"
```

### 5-b. `GetCameraBasis` を上へ移す
今は「CommandMove システム」の見出しの下の `namespace { … }` にある `GetCameraBasis` を、**丸ごと切り取って**、ファイルの頭の方の `namespace {`（`kTimeEpsilon` がある方）の中、`RebuildStates` の前に貼る。CommandMove の所の `namespace { }` は空になるので消す。
（PlayerInput も CommandMove と同じ「カメラの右と前」を使うため。同じファイルの中で、使う所より前に置く）

### 5-c. 同じ `namespace {` の中、`GetCameraBasis` の下に足す
```cpp
		// ===== マウスの狙いを2軸にする =====
		/// <summary>
		/// プレイヤーの位置 `from` から、カーソルの下の地面（`from` の高さの水平な面）への向きを、
		/// スティックと同じ「カメラから見た2軸」（x が右・y が奥、長さ1）にします。
		/// カーソルが絵の上に無い・光線が面に当たらない・ちょうど足元を指しているときは false
		/// </summary>
		/// <remarks>
		/// 光線は最後に描いたカメラ（人が見ている絵。Debug ビューなら自由なカメラ）から出す。
		/// 2軸に直すのはゲームのカメラ（GetCameraBasis）で、C# も同じカメラで地面の向きへ戻すので、
		/// どちらのカメラで見ていても地面の上の向きは合う
		/// </remarks>
		bool ReadMouseAim(World& world, const Vector3& from, Vector2& axis) {
			// --- カーソルから地面への光線 ---
			float u = 0.0f;
			float v = 0.0f;
			if (!GetGameViewCursor(u, v)) { return false; }
			Vector3 origin{};
			Vector3 direction{};
			if (!EditorView::ScreenRay(u, v, origin, direction)) { return false; }
			// 水平に近い光線は面に当たらない（当たっても遠すぎる）
			if (std::abs(direction.y) < 1e-4f) { return false; }
			const float t = (from.y - origin.y) / direction.y;
			if (t <= 0.0f) { return false; }

			// --- プレイヤーから当たった点への向き（地面の上） ---
			const float dx = origin.x + direction.x * t - from.x;
			const float dz = origin.z + direction.z * t - from.z;
			const float length = std::sqrt(dx * dx + dz * dz);
			if (length < 1e-3f) { return false; }

			// --- カメラから見た2軸に直す（CommandMove の逆） ---
			Vector2 right;
			Vector2 forward;
			GetCameraBasis(world, right, forward);
			axis = {
				(dx * right.x + dz * right.y) / length,
				(dx * forward.x + dz * forward.y) / length,
			};
			return true;
		}
```
- `GetCameraBasis` の `Vector2` は (x, z) の並び（`right.y` は z）。CommandMove が `right.x * input.x + forward.x * input.y` で地面へ出しているので、その逆（内積）で2軸へ戻している。右と前は直交していて長さ1なので、内積で戻せる。

### 5-d. `PlayerInputSystem::Update` を置き換える
`// ===== キーとパッドを読んで source に書く =====` の関数を丸ごとこれにする（頭の2つの `return` はそのまま）:
```cpp
	// ===== キーとパッドとマウスを読んで source に書く =====
	void PlayerInputSystem::Update(World& world) {
		// エディタが割り当てを「押して決める」のを待っている間（決めた物を離すまでも）は、キーもパッドもゲームに渡さない
		// （Space を決めた瞬間に跳ぶ、にならないように。入力元に書かなければ「押していない」になる）
		if (EditorView::IsCapturingInput()) { return; }
		// Debug ビューでも、ゲームはキーとパッドを読む（自由なカメラで見ながら遊べる）。
		// ただし右ボタンを押して WASDQE で飛んでいる間は、キーはカメラの物。ゲームには何も押していないことにする
		// （入力元に書かなければ、その操作は「押していない」になる。窓口の input.press は別の道なので効く）
		if (EditorView::IsDebug() && EditorView::IsEditorUsingKeys()) { return; }

		// マウスを動かしたか（狙いを「最後に触った方」にするため。全員で同じ値）
		const DIMOUSESTATE mouse = Input::GetInstance()->GetMouseMove();
		const bool mouseMoved = mouse.lX != 0 || mouse.lY != 0;

		world.ForEach<PlayerInputComponent, InputCommandComponent>(
			[&](Entity& entity, PlayerInputComponent& player, InputCommandComponent& command) {
				EnsureMap(command);
				if (!player.enabled || !command.runtime.map) { return; }
				if (mouseMoved) { player.runtime.usingMouse = true; }

				const auto& defs = command.runtime.map->GetActions();
				for (size_t i = 0; i < defs.size(); ++i) {
					InputActionState::Source& source = command.runtime.actions[i].source;
					bool hasMouseAim = false;
					for (const InputBinding& binding : defs[i].bindings) {
						// マウスの狙いは、ほかの割り当てを読み終えてから埋める（どちらを使うかを決めるため）
						if (!binding.isComposite && binding.control.kind == InputControl::Kind::MouseAim) {
							hasMouseAim = true;
							continue;
						}
						if (defs[i].type == InputActionType::Axis2) {
							// キーボードとパッドを同時に触ったら足す（長さは最後に1へ丸める）
							const Vector2 v = ReadAxis2(binding, player.pad);
							source.axis.x += v.x;
							source.axis.y += v.y;
						} else {
							source.down = source.down || ReadButton(binding, player.pad);
						}
					}

					// --- マウスの狙い（最後に触った方を使う） ---
					if (hasMouseAim && defs[i].type == InputActionType::Axis2) {
						if (source.axis.x != 0.0f || source.axis.y != 0.0f) {
							// スティックやキーに値がある（同じ更新でマウスも動かしていたら、スティックが勝つ）
							player.runtime.usingMouse = false;
						} else if (player.runtime.usingMouse) {
							const TransformComponent* transform = entity.Get<TransformComponent>();
							Vector2 aim{};
							if (transform) {
								// ワールドの位置（行ベクトルの流儀なので、ワールド行列の4行目）
								const auto& m = transform->runtime.world.m;
								if (ReadMouseAim(world, { m[3][0], m[3][1], m[3][2] }, aim)) { source.axis = aim; }
							}
						}
					}

					const float length = std::sqrt(source.axis.x * source.axis.x + source.axis.y * source.axis.y);
					if (length > 1.0f) { source.axis = { source.axis.x / length, source.axis.y / length }; }
				}
			});
	}
```
- `runtime.world` は Transform システムが作る行列で、`"systems"` では PlayerInput より後に回る。読んでいるのは**前の更新の位置**（1 フレーム古い）。狙いの向きには気にならない差。
- `InputSystems.h` の `PlayerInputSystem` のコメント「キーボードとパッドを読んで」は「キーボード・パッド・マウスを読んで」に直す。

## 手順 6. 割り当てに `Mouse.Aim` を足す
ビルドして Debug でエディタを開き、**Game → Input Map Editor** で `resources/input/shooter.json` を選ぶ。

1. 左の一覧で `Aim` を選ぶ。
2. 「+ スティック」を**右クリック** → 一覧の **`Mouse.Aim`** を選ぶ。
3. `Aim` の割り当てが `Pad.RightStick` と `Mouse.Aim` の2つになっていることを見る（変えるとすぐ保存される）。

手で書くなら `shooter.json` の `Aim` をこうする:
```json
    "Aim": {
      "type": "axis2",
      "bindings": [ "Pad.RightStick", "Mouse.Aim" ]
    }
```

## 手順 7. 狙う向きへ向く C#
**新しいファイル** `Games/Sandbox/scripts/AimFacing.cs`:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Aim"（2軸）の向きへ体を向ける。入れていないときは、最後に向いた向きのまま。
/// </summary>
/// <remarks>
/// Aim はスティックと同じ「カメラから見た2軸」（x が右・y が画面の奥）。
/// 右スティックでも、マウス（Mouse.Aim）でも、AI の SetInput でも同じ値が来るので、ここは区別しない。
/// </remarks>
public sealed class AimFacing : Behaviour
{
    public string aimAction = "Aim";
    /// <summary>これより短い入力は無視する（スティックを離す途中で向きがぶれないように）</summary>
    public float deadZone = 0.3f;

    public override void Update()
    {
        Vector2 aim = Input(aimAction).Axis;
        if (aim.LengthSquared() < deadZone * deadZone) { return; }

        // カメラの前を地面に落とす（真下を向いたカメラなら世界の奥 +Z）
        Vector3 f = Camera.Forward;
        Vector2 forward = new(f.X, f.Z);
        forward = forward.LengthSquared() > 1e-6f ? Vector2.Normalize(forward) : Vector2.UnitY;
        // 左手系（+X が右・+Y が上・+Z が奥）では、前 (x, z) の右は (z, -x)
        Vector2 right = new(forward.Y, -forward.X);

        // 2軸 → 地面の向き（X が世界の x、Y が世界の z）。CommandMove と同じ組み立て
        Vector2 dir = right * aim.X + forward * aim.Y;

        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Transform t = Transform;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(dir.X, dir.Y));
        Transform = t;
    }
}
```

## 手順 8. player に付ける・`faceMove` を切る
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`** の `player`。

1. `CommandMove` の `"faceMove": true` を **`false`** に。
2. `AimFacing` を**`Shooter` の前に**足す（部品の並び＝Behaviour が呼ばれる順。前に置くと、その更新で向いた向きへ撃つ）:
```json
        "AimFacing": {
          "aimAction": "Aim",
          "deadZone": 0.3
        },
        "Shooter": {
```
3. `Camera` の `CameraFollow` の `"look"` を `""` にする（今は `"Look"`。`shooter.json` に `Look` が無ければ何も起きないが、右スティックでカメラを回すつもりが無いことをはっきりさせる）。

エディタで付けるなら Inspector の「部品を足す」で `AimFacing` を足し、JSON で Shooter の前へ動かす。

## 手順 9. 自動テストの台本を1本足す
**新しいファイル** `Games/Sandbox/resources/tests/shooter_aim.json`:
```json
{
  "description": "全方位シューティング ② エイム: Aim の向きへ向く・離しても最後の向きのまま・動いても向きは変わらない（faceMove を切った）",
  "scene": "AL4_2_battle",
  "steps": [
    { "log": "no OS input in this test (a real mouse over the window would turn the player)" },
    { "do": "entity.set", "args": { "name": "player", "component": "PlayerInput", "value": { "enabled": false } } },
    { "wait": 0.3 },

    { "log": "Aim right: face +X (yaw 90)" },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.1 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },

    { "log": "released: keeps the last direction" },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },

    { "log": "move left without aiming: still faces +X" },
    { "do": "input.press", "args": { "action": "Move", "axis": [ -1, 0 ], "seconds": 0.3 } },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.0", "less": -2.0 },

    { "log": "Aim left: face -X (yaw -90)" },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ -1, 0 ], "seconds": 0.1 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },

    { "log": "a short tilt (inside deadZone 0.3) does not turn" },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0, 0.2 ], "seconds": 0.1 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "screenshot": "logs/tests/shooter_aim.png" }
  ]
}
```
- マウスは台本では動かせない（`input.press` は OS を通さず `source` に重ねる道なので、`Mouse.Aim` の計算は通らない）。マウスは下の「確かめ方」の 5 で手で見る。
- **頭で `PlayerInput` を切る**（2026-11-24 に足した）。台本の間も `PlayerInput` は OS のマウスを読むので、ウィンドウの上にマウスがあると `Mouse.Aim` が効いて向きが変わる。`input.press` は `InputCommand` に重ねる別の道なので、切っても効く。
- 向きの角度は Transform の保存の形（度のオイラー角）で見ている。180 度付近は ±180 のどちらで出るか決まらないので、台本では ±90 を使っている。

---

## 軽い解説
- **入力の3段のどこに足したか。** `PlayerInput`（生の値を書く）→ `InputCommand`（押した瞬間などを作る）→ 使う側。マウスは1段目にだけ足した。2段目から先は、スティックの値とマウスの値を区別しない。だから `input.press` や AI の `SetInput("Aim", …)` でも同じように向く。
- **`ReadAxis2` に入れなかった理由。** あの関数は「割り当て1つ」だけを見て値を返す。マウスの狙いは「誰からの向きか」で値が変わるので、エンティティを持っている所（`PlayerInputSystem`）で作るしかない。
- **「最後に触った方」がエンティティごとなのは**、パッドの番号（`pad`）が違う2人がいても、それぞれの狙いを別に覚えられるようにするため（マウスは1つなので、実際には1人用）。

## 確かめ方
1. ビルド（3つの構成とも通ること。CI がソリューション全体をビルドする）:
   ```
   "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
   ```
   Development と Release も同じ形で。
2. 自動テスト（`Games/Sandbox` で。終了コード 0 で全部通った）:
   ```
   ..\..\generated\outputs\EwanEditor\Development\EwanEditor.exe -game Sandbox -test resources/tests
   ```
   `shooter_aim` が通ること。`input_map` と `editor/input_map_editor` も通ること（表に名前が1つ増えただけで、ほかは変えていない）。
3. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`（終了コード 0。`[Problem] unknown control: Mouse.Aim` が出ていたら手順 2-a が効いていない）。
4. 窓口: `node project/tools/ewan/ewanctl.mjs inputmap.list` の一覧に `Mouse.Aim` があること。
5. 手で触る（ここはユーザー）: AL4_2_battle を再生して
   - マウスを動かすと、プレイヤーがカーソルの方を向く。カーソルを止めても向きはそのまま。
   - 右スティックを倒すとスティックの向きになり、マウスを少し動かすとまたカーソルの方へ戻る。
   - WASD で動いても向きは変わらない（引き撃ちできる）。J / RT で狙った方へ撃つ。
   - Inspector の PlayerInput の「狙い:」が、触った方に切り替わる。
   - Debug ビュー（Tab）の自由なカメラで見ていても、カーソルの下の地面の方を向く。

## 手引き・文書の直し
- `docs/guide/06_input.md`: パッドの行の下に「マウス: `Mouse.Aim`（2軸。プレイヤーからカーソルの下の地面への向き。スティックと同じ形で来る・最後に触った方を使う）」を足す。「エディタで直す」に「マウスの狙いは、「+ スティック」か札を右クリックして一覧から選ぶ（押して決めるでは拾わない）」を1行。章の頭の日付を直し、`node project/tools/guide/build.mjs` で HTML を作り直す。
- `docs/design/input_map_editor.md`: 「気をつけること」の `Mouse.*` の行を「`Mouse.Aim` は `IsAxisControl` で2軸の側。押して決めるでは拾わない（一覧から選ぶ）」に直す。
- `project/EwanEngine/ECS/CLAUDE.md` の「入力」に1行: 「`Mouse.Aim` は `ReadAxis2` では 0。プレイヤーの位置が要るので `PlayerInputSystem` が埋める（最後に触った方は `PlayerInput` の runtime）。2軸として読める物かは `IsAxisControl` で見る」。
- `docs/history.md` に1行: 「2026-11-xx: マウスの狙い（`Mouse.Aim`。プレイヤーからカーソルの下の地面への向きをスティックと同じ2軸で・最後に触った方を使う・押して決めるでは拾わない）。Sandbox の `AimFacing`」。
