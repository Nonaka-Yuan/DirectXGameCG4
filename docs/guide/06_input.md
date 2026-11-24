# 6. 入力

（2026-11-24 時点）

## 操作の名前で読む
ゲームは「Space キー」ではなく **操作の名前**（`Jump`）で読む。キーやパッドの割り当ては JSON に書く。
AI も同じ `InputCommand` に値を入れるので、動かす側は人か AI かを知らなくてよい。

## 割り当て（`resources/input/default.json`）
```json
{
  "actions": {
    "Move": {
      "type": "axis2",
      "bindings": [
        { "up": "Key.W", "down": "Key.S", "left": "Key.A", "right": "Key.D" },
        "Pad.LeftStick"
      ],
      "doubleTapSeconds": 0.2
    },
    "Jump": { "type": "button", "bindings": [ "Key.Space", "Pad.A" ], "doubleTapSeconds": 0.2 },
    "Fire": { "type": "button", "bindings": [ "Key.J", "Pad.X" ] }
  }
}
```
- `type`: `button`（押す）か `axis2`（2軸。スティック・十字）。
- キー: `Key.A`〜`Key.Z`・`Key.Space`・`Key.Enter`・`Key.Escape`・`Key.Tab`・`Key.LeftShift`・`Key.LeftCtrl`・`Key.Up` / `Down` / `Left` / `Right` など。
- パッド: `Pad.A` / `B` / `X` / `Y`・`Pad.LB` / `RB`・`Pad.LT` / `RT`・`Pad.Start` / `Back`・`Pad.DPadUp` など・`Pad.LeftStick` / `RightStick`。
- マウス: `Mouse.Left` / `Right` / `Middle`（ボタン）・`Mouse.Aim`（2軸。プレイヤーからカーソルの下の地面への向き。スティックと同じ形で届く）。
  - ボタンは **ゲームの絵の上で押し始めた物だけ** が届く（パネルを押しても、Debug ビューで物を選んでも届かない）。絵の外へ出ても、離すまで続く。
  - `Mouse.Aim` とスティックの両方を割り当てたら、**最後に触った方** を使う。
  - UI のボタンを押したクリックも届く。メニューを開いている間は `PlayerInput` の `enabled` を false にする。
- `doubleTapSeconds`: この秒の間に2回でダブルタップ（人の手の速さなので、スローでも伸びない）。
- **書き換えて保存すると、動いているゲームにそのまま効く**（約0.5秒。再生を止めなくてよい）。書きかけで壊れた JSON のときは前の割り当てのまま動き、ログに `[Problem]` が出る。
- 知らない名前・知らないキー（`binding` と打ち間違えたなど）もログに `[Problem]` が出る。
- 操作の並びはファイルに書いた順のまま。

## エディタで直す（Input Map Editor）
メニューの **Game → Input Map Editor**（コマンドパレットの「Input Map Editor を出す」）。

- 上でファイル（`resources/input/*.json`）を選ぶ。「新しいファイル...」は今のファイルを写して作る（シーンごとに少し違う割り当てを作るとき）。
- 左が操作の一覧、右が選んだ操作の欄。押している操作は緑になる（割り当ての確かめに）。
- **割り当ての札を押してから、キーかパッドを押すと決まる。** 右クリックで一覧から選ぶこともできる（手元に無いパッドの割り当ても）。
  - `button`: キー・パッドのボタン・トリガー。
  - マウスは押して決めるでは拾わない（札を押すのもクリックなので）。**「+ キー / ボタン」・「+ スティック」か札を右クリックして、一覧から選ぶ**。
  - `axis2`: 「+ スティック」はスティックを大きく倒す。「+ 上下左右（4つ）」は 上 → 下 → 左 → 右 と続けて押す（WASD・十字キー）。
  - 待つのは 5 秒。やめるのは「やめる」。**待っている間と、決めたキーを離すまでは、ゲームにその入力は届かない**（Space を決めてもキャラは跳ばない）。
- 同じキーが2つの操作に入っていると札が橙になる（わざとならそのままでよい）。
- **変えるとすぐ保存し、再生中でもすぐ効く。** 元に戻すは無いので、戻すなら git で。
- 操作の名前を変えても、C# の `Input("Jump")` やシーンの `CommandMove` の `action` は書き換わらない。「使っている所」の「探す」で、その名前を書いているファイルを確かめる。
- パッドは 0 番を読む。

## エンティティに付ける
| 部品 | 中身 |
|---|---|
| `InputCommand` | 割り当ての JSON（`map`）。操作の今の状態を持つ |
| `PlayerInput` | キーボードとパッド（`pad` 番目）を読んで InputCommand に入れる |
| `CommandMove` | 2軸の操作で動かす（速さ・カメラ基準・進む向きを向く）。`CharacterBody` があれば壁で止まる（[キャラを歩かせる](19_character.md)） |

## C# で読む
```csharp
InputAction jump = Input("Jump");
if (jump.Pressed) { ... }      // 押した瞬間
if (jump.Down) { ... }         // 押している間
if (jump.Released) { ... }     // 離した瞬間
if (jump.DoubleTap) { ... }    // 2回目を押した瞬間
if (jump.SingleTap) { ... }    // 1回押しが確定した（2回目が来なかった）
Vector2 move = Input("Move").Axis;
```

## AI から入れる
`PlayerInput` を付けないエンティティに、スクリプトから操作を入れる。読む側は人のときと同じで、`Pressed` なども同じように立つ。
```csharp
Entity.SetInput("Move", new Vector2(0.0f, 1.0f)); // 2軸
Entity.SetInput("Fire", true);                    // ボタン
```
- **押している間、更新ごとに呼ぶ。** 呼ばなかった更新は「押していない」。
- 効くのは次の更新の `InputCommand` から（1フレーム遅れるが、毎回同じ順なので同じ入力なら同じ結果）。
- 割り当て（`map`）に無い名前は `false` が返り、問題として1回報告される。

## くわしく
`project/EwanEngine/ECS/CLAUDE.md` の「入力」
