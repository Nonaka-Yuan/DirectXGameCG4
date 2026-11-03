# 6. 入力

（2026-11-03 時点）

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
- `doubleTapSeconds`: この秒の間に2回でダブルタップ（人の手の速さなので、スローでも伸びない）。

## エンティティに付ける
| 部品 | 中身 |
|---|---|
| `InputCommand` | 割り当ての JSON（`map`）。操作の今の状態を持つ |
| `PlayerInput` | キーボードとパッド（`pad` 番目）を読んで InputCommand に入れる |
| `CommandMove` | 2軸の操作で動かす（速さ・カメラ基準・進む向きを向く） |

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

## くわしく
`project/EwanEngine/ECS/CLAUDE.md` の「入力」
