# 3. はじめてのゲーム

（2026-11-03 時点）

箱を WASD で動かし、J で弾を撃ってコインを取り、点数を出す。当たった所には火花が出る。
Sandbox にある部品・スクリプト・プレハブを組み合わせ、最後に C# を1本書く。

## 1. シーンを作る
1. EwanEditor を Debug で起動し、**File → ゲームを開く → Sandbox** にする（この章は Sandbox の部品とプレハブを使う）。
2. **File → 新しいシーン...** で `tutorial` と打って作る。光・空・地面・カメラが入ったシーンが開く。

## 2. 動かせる箱（プレイヤー）
1. Hierarchy の **+ エンティティ** で作り、Inspector で名前を `Player` にする。
2. **+ 部品を足す** で次を付けて、値を入れる。

| 部品 | 値 | 役目 |
|---|---|---|
| Transform | 位置 `0, 0.5, 0` | 置く場所 |
| MeshRenderer | モデル `engine:cube`、色は好きに | 見た目 |
| InputCommand | 割り当て `resources/input/default.json` | 操作の名前（Move・Jump・Fire）を読む |
| PlayerInput | （そのまま） | キーボード・パッドを読む |
| CommandMove | 操作の名前 `Move`、速さ `6`、カメラ基準 ✓、進む向きを向く ✓ | Move で動かす |

3. ▶（Ctrl+P）で再生して WASD で動けば成功。■ で止める。

> 部品は「値」、動かすのはシステム。シーンの `"systems"` に `PlayerInput`・`InputCommand`・`CommandMove` が並んでいるので動く（基本の形に入っている）。

## 3. 撃つ
1. Player に **Shooter**（C# の部品）を足す。Fire（J キー・パッドの X）で、前にプレハブ `Shot` を出す。
2. 再生して J を押すと、弾が前へ飛ぶ。

`Shot` プレハブ（`resources/prefabs/Shot.json`）は、弾の見た目・当たり判定・`Shot` スクリプト・尾のエフェクトを持っている。

## 4. コインを置く
1. Assets の **Prefab → Coin** を Hierarchy へドラッグ（かダブルクリック）して、Player の前に置く。
2. 再生して撃つと、コインに当たって両方消え、当たった所に火花（エフェクト `hit_spark`）が出る。

当たると何が起きるかは `scripts/Shot.cs` の `OnHitEnter` に書いてある（相手が `Collectible` なら点を足して消す）。

## 5. 点数を出す
1. **+ エンティティ** で `Score` を作り、次を付ける。

| 部品 | 値 |
|---|---|
| UIRect | 寄せる所 `1, 0`（右上）、基準点 `1, 0`、位置 `-40, 40`、大きさ `300, 80` |
| Label | 文字 `SCORE 0`、字の大きさ `56`、太さ `700` |
| ScoreBoard | （そのまま） |

2. 再生してコインを取ると `SCORE 1` になる。`Shot` が `ScoreBoard` を持つ物の `score` を足し、`ScoreBoard` が Label の文字を書き換えている。

## 6. 自分で C# を書く: コインを回す
`Games/Sandbox/scripts/Spinner.cs` を作る（**File → 新しいゲーム** で作ったゲームには、同じ物が最初から入っている）。
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>Y 軸のまわりに回り続ける</summary>
public sealed class Spinner : Behaviour
{
    /// <summary>1秒に回る角度（public なのでインスペクタに出て、シーンに保存される）</summary>
    public float degreesPerSecond = 90.0f;

    public override void Update()
    {
        Transform t = Transform;
        // 毎秒の値 × この更新で進んだ秒
        float angle = degreesPerSecond * MathF.PI / 180.0f * Time.DeltaTime;
        t.Rotation = Rotations.Then(t.Rotation, Rotations.AxisAngle(Vector3.UnitY, angle));
        Transform = t;
    }
}
```
1. 保存すると、動いているエンジンが自動でビルドして入れ替える（Scripts パネルに「入れ替えた」）。
2. Coin を選び、**+ 部品を足す → Spinner**。再生すると回る。インスペクタで `degreesPerSecond` を変えるとすぐ変わる。
3. 全部のコインを回したいなら、プレハブのファイル `resources/prefabs/Coin.json` の `components` に `"Spinner": {}` を足す（エディタでプレハブを開いて直す仕組みはまだ無い。→ [8. プレハブ](08_prefabs.md)）。シーンを読み直すと、置いたコイン全部が回る。

## 7. 保存する
止めてから **Ctrl+S**。`resources/scenes/tutorial.json` に書かれる。中を開くと、エディタで作った物がそのまま JSON になっている（→ [4. シーンとエンティティ](04_scenes.md)）。

## 次に
- 跳ぶ: Player に `BoxHop`（Space で跳ぶ・2回で回る。着地で輪のエフェクト）
- 壁: 箱に `Collider`（形 aabb・レイヤー `Wall`）を付けると、Player が止まる（Player の Collider の当たる相手に `Wall`）→ [7. 当たり判定](07_collision.md)
- 別のシーンへ: 扉のプレハブ `Door` と `SceneDoor`（→ [4. シーンとエンティティ](04_scenes.md)）
