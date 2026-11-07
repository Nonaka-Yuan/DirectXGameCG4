# 攻撃を作る（アクションゲームの作り方の例）

（2026-11-07 時点）

攻撃を**スクリプトに1つずつ書かない。** C# には「攻撃を流す仕組み」を1回だけ書き、攻撃ごとの違いは JSON に書く。

見本は Sandbox の `action` シーン（File → シーンを開く）。WASD で動き、J で 3 段攻撃。

| どこに | 何が |
|---|---|
| `resources/moves/robot.moves.json` | 攻撃ごとの数値（発生・長さ・ダメージ・キャンセル・音・エフェクト） |
| `scripts/MoveRunner.cs` | 攻撃を流す仕組み（どの攻撃でも同じ） |
| `scripts/Health.cs` | 受ける側（体力・のけぞり） |

`MoveRunner` と `Health` はエンジンの機能ではなく、Sandbox の C# で、ほかのゲームへ写して使える。

## 攻撃のデータ
```json
{
  "bufferFrames": 8,
  "startMoves": { "Fire": "slash1" },
  "moves": {
    "slash1": {
      "clip": "Slash1",
      "fadeFrames": 3,
      "totalFrames": 30,
      "sound": "shot",
      "step": { "startFrame": 6, "endFrame": 12, "speed": 3 },
      "hitbox": {
        "startFrame": 9, "endFrame": 14,
        "center": [0, 1.1, 1.0], "size": [1.6, 1.2, 1.4],
        "damage": 30, "hitStopFrames": 5, "stunFrames": 18, "knockbackSpeed": 2,
        "effect": "hit_spark", "hitSound": "hit"
      },
      "cancels": [ { "startFrame": 14, "endFrame": 28, "input": "Fire", "to": "slash2" } ]
    }
  }
}
```
時間は全部フレーム（60 で 1 秒）。

| キー | 中身 |
|---|---|
| `bufferFrames` | 押してからこのフレームまでは入力を覚えておく（少し早く押しても次の攻撃に入る） |
| `startMoves` | 何もしていないときに、どの入力でどの攻撃を始めるか |
| `clip` / `fadeFrames` | 流すクリップと、前の姿勢から混ぜるフレーム |
| `totalFrames` | 攻撃全体の長さ。過ぎると動けるようになる。**クリップの長さは関係ない** |
| `sound` | 始めに鳴らす音 |
| `step` | この間、前へ `speed`（m/秒）で進む（踏み込み） |
| `hitbox` | この間だけ当たりを出す。箱はキャラから見た位置と大きさ。同じ相手には1回だけ当たる |
| `damage` / `hitStopFrames` / `stunFrames` / `knockbackSpeed` | ダメージ・ヒットストップ・相手ののけぞり・相手を押す速さ |
| `effect` / `hitSound` | 当たった所に出すエフェクトと音 |
| `cancels` | この間に `input` を押すと `to` の攻撃へ。押してあれば窓が開いたときに入る |

**保存すると、次の攻撃から効く**（再生を止めなくてよい）。知らないキーは `[Problem]` に出る。

## 新しい攻撃を足す
1. モデルにクリップを足す（クリップが無くても、判定は動く）。
2. `moves` に名前を足して、数値を書く。
3. つなげたいなら、前の攻撃の `cancels` に足す。

C# は触らない。データで書けない動きの技（敵へ追いかける誘導など）が出てきたら、そのときに `MoveRunner` へ項目を足す。

## シーンの作り方
| エンティティ | 部品 |
|---|---|
| 動かすキャラ | `MeshRenderer`・`Animation`・`InputCommand`・`PlayerInput`・`CommandMove`・`Collider`（カプセル）・`CharacterBody`・`MoveRunner` |
| 当たりの箱（キャラの子） | `Collider`（`enabled` は false、`layer` は `PlayerAttack`、`hits` は `Enemy`、`solid` は false） |
| 受ける物 | `MeshRenderer`・`Animation`・`Collider`（`layer` は `Enemy`、`hits` は床の層）・`CharacterBody`・`Health` |
| 床 | `Collider`（`solid` は true、`movable` は false） |

踏み込みとノックバックは `CharacterBody` に頼むので、壁を抜けない（[キャラを歩かせる](19_character.md)）。`"systems"` の `Behaviours` の後に `CharacterBody` を置く。

## 当てた側と受ける側
当てた側は、相手の部品を取ってメソッドを呼ぶ（[5. C# スクリプト](05_scripts.md)）。別の受け方（壊れる箱など）を足すときは、`MoveRunner` が取る部品を増やす。
```csharp
if (hit.Other.GetComponent<Health>() is Health target)
{
    target.TakeHit(box.damage, box.stunFrames, Transform.Forward * box.knockbackSpeed);
}
```
当たりの箱は `Entity.FindChild("Hitbox")` で自分の子から探すので、同じプレハブを何体出しても取り違えない。

## 当たりを線で見る
Hierarchy の **当たり判定** にチェックを入れて再生すると、当たりの箱が線で見える。発生や大きさの調整に使う。

## 気をつけること
- **判定は数値だけで決まる。** アニメーションを差し替えても攻撃の性能は変わらない。絵を数値に合わせる。
- 同じ入力なら同じ結果になる（フレームはゲームの時間で数える）ので、台本で確かめられる（`resources/tests/action_combo.json`）。
- 自分のクラスへ `JsonSerializer` で読まない。C# の入れ替えで古いコードを捨てられなくなる（`[Problem] old scripts are still referenced`）。`JsonNode` で読む。

## くわしく
[5. C# スクリプト](05_scripts.md)・[アニメーション](17_animation.md)・[7. 当たり判定](07_collision.md)・[キャラを歩かせる](19_character.md)・[12. 時間](12_time.md)
