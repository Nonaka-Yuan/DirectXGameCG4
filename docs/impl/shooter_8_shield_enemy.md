# 全方位シューティング ⑧ 盾の敵（盾をプレイヤーへ向ける・正面の弾は盾で跳ね返る）

場所: `Games/Sandbox`。**C++ は書かない。** 先に ⑦（`docs/impl/shooter_7_bounce_power.md`）を済ませておく（盾で跳ねた弾が強くなるのは ⑦ の仕組み）。
2026-12-02 に Claude がこの手順書を作り、同じ日に Claude が実装した（ユーザーが今回だけ任せた）。この手順書は、同じ物を自分で書くときの手順と、なぜそうしたかの記録。同じ中身を、捨てる写しのゲームで書いて、台本と起動テストが通るところまで確かめてある。

## 決めたこと（2026-12-02 にユーザーと決めた）
- 盾の敵は**その場から動かず**、盾をプレイヤーへ向ける。
- 正面から撃った弾は**盾で跳ね返る**（体力は減らない）。跳ね返ったぶん、弾は強くなる（⑦）。
- 横や後ろから当てれば、ふつうの敵と同じく体力が減る（体力 3・1 秒で復活）。
- 向きを変える速さは **1 秒に 90 度**（Claude が決めた。プレハブの値なので、触って直す）。速さに上限があるので、回り込めば背中を取れる。

---

## 何を・なぜ（設計の要点）

### 1. 盾は「敵に付いて回る壁」
盾を、敵の子のエンティティにして、当たりの層を **`wall`** にする。
```
ShieldEnemy（体。layer: Enemy・体力・向きを変える）
└─ Shield（盾。layer: wall。体の前 1.0 m）
```
- ⑤の跳ね返り（`Shot.TryBounce`）は「`bounceLayer`（`wall`）の物に当たったら跳ねる」なので、**`Shot` を1行も変えずに**盾で跳ね返る。向きは光線で盾の面から取るので、盾が回っていても正しく折り返す。跳ねた回数にも数えるので、盾で跳ねた弾は強くなる（⑦）。
- 盾は `solid` なので、プレイヤーも盾を通り抜けられない（壁と同じ）。
- 「盾に当たった弾は消える」にしたくなったら、盾の層を別の名前（`Shield` など）にして、`PlayerShot` の `hits` に足すだけでよい。

### 2. 向きを変えるのは、人と同じ `AimFacing`（AI は `Aim` を入れるだけ）
決まり「**AI も人も `InputCommand` だけを出す**」に合わせて、2つに分ける。
```
AimAtTarget（AI。player の方へ "Aim" を入れる）──▶ InputCommand ──▶ AimFacing（向きを変える。プレイヤーと同じ部品）
```
- `AimAtTarget` は向きを直接書き換えない。`Entity.SetInput("Aim", 向き)` で入れるだけ。
- 向きを変えるのはプレイヤーと同じ `AimFacing`。あとで「プレイヤーが操作する盾の敵」や「別の AI」を作っても、`AimFacing` は変えなくてよい。

`AimFacing` には欄を2つ足す。既定の値はプレイヤーの今の動きと同じなので、プレイヤーのシーンは直さなくてよい。
| 欄 | 既定 | 盾の敵 | 中身 |
|---|---|---|---|
| `cameraRelative` | `true` | `false` | `true`: Aim を「カメラから見た2軸」で読む（人のスティック・マウス）。`false`: 世界の (x, z) で読む（AI） |
| `turnDegreesPerSecond` | `0` | `90` | 1 秒に回れる角度。0 ならすぐその向き |

`cameraRelative` を分けたのは、**AI の計算をカメラに頼らない**ため（カメラは見せ方で、ロジックの根拠にしない）。`CommandMove` の `cameraRelative` と同じ決まり。

### 3. 敵の入力の割り当ては、`Aim` だけの表
`InputCommand` には割り当ての表（`map`）が要る。敵は人の入力を読まない（`PlayerInput` を付けない）ので、**`Aim` だけで、ボタンもスティックも割り当てない**表 `resources/input/enemy.json` を作る。

### 4. 盾と体の間をあける
弾は1回の更新で 0.6 m 進む（36 m/s ÷ 60）。盾と体が近いと、正面から来た弾が**同じ更新で盾と体の両方に触れて**、体力が減ってしまうことがある。
- 盾の前の面は体の中心から 1.15 m、体の前の面は 0.5 m。弾（半径 0.15）が盾に触れてから体に触れるまで 0.65 m 進む必要があり、1回の更新（0.6 m）では届かない。
- **弾を速くするとき（約 39 m/s より上）は、盾を体から離す**（`Shield` の `position` の z を大きく）。

### 5. 復活は今までの仕組みのまま
`Enemy` の `prefab` を `"ShieldEnemy"` にするだけ。`EnemyRespawner` は Transform（場所・向き・大きさ）をまるごと覚えているので、**消えたときの向きのまま**復活する。
ただし盾のぶん体が大きくなる（盾の角まで中心から 1.4 m）ので、`EnemyRespawner` の `clearRadius` を **2.5** に上げる（重なって出ると、プレイヤーが床を抜ける。⑥）。

---

## 手順 1. `AimFacing.cs` に欄を2つ足す
**`Games/Sandbox/scripts/AimFacing.cs`**（全部置き換え）:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Aim"（2軸）の向きへ体を向ける。入れていないときは、最後に向いた向きのまま。
/// </summary>
/// <remarks>
/// 人の Aim はスティックと同じ「カメラから見た2軸」（x が右・y が画面の奥）。
/// 右スティックでも、マウス（Mouse.Aim）でも同じ値が来るので、ここは区別しない。
/// AI（AimAtTarget）は世界の向き (x, z) を入れるので、cameraRelative を false にする（CommandMove と同じ決まり）。
/// </remarks>
public sealed class AimFacing : Behaviour
{
    public string aimAction = "Aim";
    /// <summary>これより短い入力は無視する（スティックを離す途中で向きがぶれないように）</summary>
    public float deadZone = 0.3f;
    /// <summary>true: Aim をカメラから見た2軸として読む（人）。false: 世界の (x, z) として読む（AI）</summary>
    public bool cameraRelative = true;
    /// <summary>1秒に回れる角度（度）。0 なら、すぐその向きになる</summary>
    public float turnDegreesPerSecond = 0.0f;

    public override void Update()
    {
        Vector2 aim = Input(aimAction).Axis;
        if (aim.LengthSquared() < deadZone * deadZone) { return; }

        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Vector3 dir = cameraRelative ? CameraPlane.ToWorld(aim) : new Vector3(aim.X, 0.0f, aim.Y);
        float yaw = MathF.Atan2(dir.X, dir.Z);
        Transform t = Transform;
        if (turnDegreesPerSecond > 0.0f)
        {
            // 今の向きから、回れる分だけ近づける（近い回り方で）
            Vector3 f = t.Forward;
            float current = MathF.Atan2(f.X, f.Z);
            float delta = MathF.IEEERemainder(yaw - current, MathF.Tau);
            float maxStep = turnDegreesPerSecond * (MathF.PI / 180.0f) * Time.DeltaTime;
            yaw = current + Math.Clamp(delta, -maxStep, maxStep);
        }
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, yaw);
        Transform = t;
    }
}
```
- `MathF.IEEERemainder(yaw - current, MathF.Tau)`: 角度の差を -180〜180 度に直す（350 度回るより、-10 度回る方を選ぶ）。
- `turnDegreesPerSecond * (π / 180) * Time.DeltaTime`: 1回の更新で回れる角度（度 → ラジアン × 秒）。決まり「毎秒の値 × DeltaTime」どおり。

## 手順 2. 狙う AI
**新しいファイル** `Games/Sandbox/scripts/AimAtTarget.cs`:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 決めた相手の方へ "Aim" を入れる、いちばん小さい AI。向きを変えるのは AimFacing（人の右スティックと同じ道）。
/// </summary>
/// <remarks>入れるのは世界の向き (x, z)。受ける AimFacing は cameraRelative を false にする</remarks>
public sealed class AimAtTarget : Behaviour
{
    /// <summary>狙う相手の名前</summary>
    public string target = "player";
    public string aimAction = "Aim";

    public override void Update()
    {
        if (World.Find(target) is not Entity other) { return; }
        Vector3 d = other.Transform.Position - Transform.Position;
        Vector2 flat = new(d.X, d.Z);
        if (flat.LengthSquared() < 1e-6f) { return; }
        Entity.SetInput(aimAction, Vector2.Normalize(flat));
    }
}
```

> 保存したら、ログに `error CS` が無いこと・`loaded 0 C# system(s) and 26 C# component(s)` を見る（1つ増える）。

## 手順 3. 敵の入力の割り当て
**新しいファイル** `Games/Sandbox/resources/input/enemy.json`:
```json
{
  "actions": {
    "Aim": {
      "type": "axis2",
      "bindings": []
    }
  }
}
```

## 手順 4. 盾の敵のプレハブ
**新しいファイル** `Games/Sandbox/resources/prefabs/ShieldEnemy.json`。体の見た目と当たりは `Enemy` と同じで、色だけ紫に。盾は水色の板:
```json
{
  "entities": [
    {
      "name": "ShieldEnemy",
      "components": {
        "Transform": {
          "position": [ 0.0, 0.5, 0.0 ]
        },
        "MeshRenderer": {
          "blend": "normal",
          "color": [ 0.55, 0.15, 0.85, 1.0 ],
          "model": "engine:sphere",
          "shading": "toon"
        },
        "Material": {
          "emissiveIntensity": 1.0,
          "halftoneAngle": 30.0,
          "halftoneDot": 0.6,
          "halftoneSize": 8.0,
          "outlineColor": [ 0.06, 0.05, 0.08 ],
          "outlineFromCenter": false,
          "outlineWidth": 0.0,
          "roughness": 0.5,
          "toonBandFills": [],
          "toonInkColor": [ 0.17, 0.1, 0.22 ],
          "toonShadowColor": [ 0.55, 0.55, 0.7 ],
          "toonSmoothness": 0.05,
          "toonSteps": 2
        },
        "Collider": {
          "center": [ 0.0, 0.0, 0.0 ],
          "enabled": true,
          "hits": [ "*", "PlayerShot", "player" ],
          "layer": "Enemy",
          "movable": false,
          "shape": "obb",
          "size": [ 1.0, 1.0, 1.0 ],
          "solid": true
        },
        "InputCommand": {
          "map": "resources/input/enemy.json"
        },
        "AimAtTarget": {
          "target": "player"
        },
        "AimFacing": {
          "cameraRelative": false,
          "turnDegreesPerSecond": 90.0
        },
        "Enemy": {
          "hp": 3,
          "prefab": "ShieldEnemy",
          "respawnSeconds": 1.0
        }
      }
    },
    {
      "name": "Shield",
      "components": {
        "Transform": {
          "parent": "ShieldEnemy",
          "position": [ 0.0, 0.0, 1.0 ],
          "scale": [ 1.6, 1.0, 0.3 ]
        },
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 0.55, 0.85, 1.0, 1.0 ],
          "shading": "toon"
        },
        "Collider": {
          "shape": "obb",
          "size": [ 1.0, 1.0, 1.0 ],
          "layer": "wall",
          "hits": [],
          "solid": true,
          "movable": false
        }
      }
    }
  ]
}
```
- 部品の並び（= Behaviour の呼ばれる順）は `AimAtTarget` → `AimFacing` → `Enemy`。
- 盾の大きさは `Transform` の `scale`（幅 1.6・高さ 1・厚さ 0.3）。`Collider` の `size` は 1 のまま（`scale` が掛かる）。

## 手順 5. シーンに置く
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`**（エディタで開いたまま手で書き換えたら、Ctrl+S の前に読み直す）。エディタの Assets の `ShieldEnemy` をドラッグしてもよい。

5-a. `EnemyRespawner` の前に、盾の敵を1体足す（右半分のまん中。手前の `Enemy` の後ろに立つ）:
```json
    {
      "name": "ShieldEnemy",
      "prefab": "ShieldEnemy",
      "components": {
        "Transform": {
          "position": [ 8.0, 0.5, 0.0 ]
        }
      }
    },
```
5-b. `EnemyRespawner` の `clearRadius` を `2.5` に:
```json
        "EnemyRespawner": {
          "clearRadius": 2.5
        }
```

## 手順 6. 台本
**新しいファイル** `Games/Sandbox/resources/tests/shooter_shield.json`:
```json
{
  "description": "全方位シューティング ⑧ 盾の敵: 盾をプレイヤーへ向ける（1秒に 90 度まで）・正面の弾は盾で跳ね返って体力は減らない・跳ね返った弾は強くなる・後ろからなら当たる",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 0, 0.5, 9 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -2, 0.5, -4 ] } } },
    { "do": "prefab.spawn", "args": { "prefab": "ShieldEnemy", "position": [ 4, 0.5, -4 ] } },

    { "log": "it turns toward the player, 90 degrees a second: 0.5 s -> 45 degrees, 1 s -> facing (yaw -90)" },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Transform.rotation.1", "near": -45, "tolerance": 4 },
    { "wait": 0.7 },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "Shield" }, "at": "worldPosition", "near": [ 3, 0.5, -4 ], "tolerance": 0.01 },

    { "log": "a shot from the front bounces off the shield (yaw 90 -> -90) and does no damage" },
    { "do": "input.press", "args": { "name": "player", "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "name": "player", "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 2.9 },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Enemy.hp", "equals": 3 },
    { "wait": 3.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "from behind: the shot hits the body before it can turn" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 10, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "name": "player", "action": "Aim", "axis": [ -1, 0 ], "seconds": 0.05 } },
    { "wait": 0.05 },
    { "do": "input.press", "args": { "name": "player", "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.25 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Enemy.hp", "equals": 2 },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Transform.rotation.1", "less": -50 },

    { "log": "2 s later it has turned to face the player again (yaw 90)" },
    { "wait": 2.0 },
    { "expect": "entity.get", "args": { "name": "ShieldEnemy" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "screenshot": "logs/tests/shooter_shield.png" }
  ]
}
```
- 盾の敵は台本の中で `prefab.spawn` で出す（`shooter_test` シーンは変えない。ほかの台本に盾の敵が混ざらないように）。
- **`input.press` には `"name": "player"` を付ける。** 名前を省くと「`InputCommand` を持つ最初の物」に入り、盾の敵が `Aim` を受け取ってしまう（作っている途中に実際にそうなった）。
- 後ろから撃つ例は、敵が振り向く前（0.25 秒で 22 度しか回れない）に当たることを見ている。

---

## 軽い解説
- **`World.Find("player")`**: 名前でエンティティを探す。名前はプレハブの `target` に書くので、狙う相手を変えるのはデータだけでよい。
- **`Entity.SetInput("Aim", 値)`**: AI の入力。効くのは次の更新の `InputCommand` から（1回の更新ぶん遅れる。人の入力と同じ道を通るため）。
- **子の `Transform`** は親から見た値。親（体）が回ると、盾も一緒に回る。

## 気をつけること
- 盾は `wall` の層なので、**ほかの物からも壁に見える**（プレイヤーは通れない・カメラの壁よけの対象にもなりうる）。
- `target` の名前（`player`）を変えたら、盾の敵は向きを変えなくなる（黙って止まる）。
- 盾の敵を大きくしたら、`EnemyRespawner` の `clearRadius` と、盾の位置（4 の弾の速さとの関係）を見直す。
- 正面でも、盾の幅（1.6 m）より外を通る弾は体に当たる。盾の幅で「どれだけ守るか」を調整できる。

## 確かめ方
1. ログに `error CS` と `[Problem]` が無いこと。
2. `Games/Sandbox` で自動テスト（Debug と Development）:
```powershell
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
```
   終了コード 0。`shooter_shield` が通ること。
3. 起動テスト（`-scene AL4_2_battle -smoke -frames 120 -screenshot logs/smoke.png`。終了コード 0）と、撮った絵で紫の敵の盾がプレイヤーの方を向いていること。
4. 手で触る: 正面から撃つと弾が戻ってくる。右の壁に撃って跳ね返した弾で、背中に当たる。走って回り込むと、盾がゆっくり追ってくる。

## 文書の直し
- `docs/design/tests.md` の台本の一覧に `shooter_shield`: 「全方位シューティング: 盾の敵は盾をプレイヤーへ向ける（1秒に 90 度まで）・正面の弾は盾で跳ね返って体力は減らない・後ろからなら当たる」。
- `docs/guide/05_scripts.md` の見本の一覧: `AimFacing` を「狙う向きを向く。`turnDegreesPerSecond` で回る速さ・`cameraRelative: false` で AI の世界の向き」に、`AimAtTarget`（決めた相手の方へ Aim を入れる AI）を足す。`node project/tools/guide/build.mjs`。
- `docs/history.md` に1行: 「2026-12-02: 盾の敵（Sandbox の プレハブ `ShieldEnemy`。盾は子の `wall` の板で、弾は盾で跳ね返る。向きは AI の `AimAtTarget` が Aim を入れ、`AimFacing` に `turnDegreesPerSecond`・`cameraRelative`。ユーザーと決めた。`docs/impl/shooter_8_shield_enemy.md`）」。
