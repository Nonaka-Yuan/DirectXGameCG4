# 全方位シューティングのプレイヤー ③ 射撃（押している間、撃ち続ける）

場所: `Games/Sandbox` のシーン `AL4_2_battle`。② が済んでいること（`AimFacing` で狙う向きを向く）。

この回は **C++ を書かない**。C#（`Shooter` と `Shot` に欄を1つずつ）・プレハブ1つ・シーンの JSON・台本だけ。

## 作る物
- RT / J を押している間、8 フレーム（1 秒に 7.5 発）ごとに、向いている方へ撃ち続ける。離したら止まる。
- 弾は壁で消える。

---

## 何を・なぜ（設計の要点）

### 1. `Shooter` に `automatic` を足す（新しいスクリプトは作らない）
今の `Shooter` は `Pressed`（押した瞬間）で撃つ。これを `Down`（押している間）に替えるだけで撃ち続けられるが、`Shooter` は `main` と `room2` のシーンも使っている。
そこで **`automatic`（既定 false ＝ 今までどおり）** という欄を足し、このシーンだけ true にする。違いはデータ（シーンの JSON）に置き、既定値の意味は変えない。

### 2. 間隔は「上書き」ではなく「足す」
今は撃ったら `cooldown = cooldownFrames` と上書きしている。1発ずつならこれでよいが、撃ち続けると**端数が毎回捨てられて間隔が延びる**。
たとえばスロー 0.5 では1回の更新で 0.5 フレームずつ減るので割り切れるが、0.3 では 8 ÷ 0.3 = 26.67 回で、毎回 27 回に切り上がる。
`cooldown += cooldownFrames` なら、行き過ぎた分（マイナスの端数）が次の間隔から引かれ、平均の間隔が合う。
その代わり**撃たずに過ぎた分が貯まらないように**、撃てる状態で撃っていないときは 0 に戻す（戻さないと、しばらく撃たなかった後に続けて何発も出る）。

> 数えるのは秒ではなくフレーム（`Time.FrameDelta`）。`docs/design/time.md` の決まりで、射撃の間隔は格闘の硬直と同じ数え方。スローでは間隔も延び、ヒットストップの間は進まない。

### 3. 弾のプレハブを分ける（`PlayerShot`）
今の `Shot` をそのまま使うと、3つ困る。
| 困ること | 理由 |
|---|---|
| 壁を素通りする | `Shot` の `hits` は `Coin`・`Wall`・`Crate`。このシーンの壁の `layer` は小文字の `wall`（大文字小文字は区別する） |
| カメラがずっと揺れる | 当たるたびに `Camera.Shake(0.25)`。揺れは足し算なので、1 秒に 7.5 発当て続けると止まらない |
| 敵を足したときに混ざる | 敵の弾と味方の弾を `layer` で分けたい |

`Shot` を直すとほかのシーンに効くので、**`PlayerShot` という別のプレハブ**にする。動き（`Shot.cs`）は同じ物を使い、違いはデータだけ。揺れの強さは `Shot.cs` に欄（`hitShake`。既定は今までと同じ 0.25）を出し、`PlayerShot` では 0 にする。

### 4. シーンの壁を直す
確かめたところ、壁のデータに2つ抜けがあった。
| 壁 | 今 | 起きること |
|---|---|---|
| `wall2`（左） | `Collider` が無い | **弾もプレイヤーも素通りし、左へ歩くと落ちる** |
| `wall3`（右）・`wall4`（手前） | `layer` が `Default` | 弾が素通りする（プレイヤーは止まる） |

---

## 手順 0. ② の台本を足す（まだなら）
② の手順 9 の `shooter_aim.json` がまだ無い。手順書の台本に**欠陥があったので直した**（2026-11-24）。`docs/impl/shooter_2_aim.md` の手順 9 から、今の形で作る。

> 欠陥: 台本の間も `PlayerInput` は OS のマウスを読むので、ウィンドウの上にマウスがあると `Mouse.Aim` が効いて落ちる（この PC で実際に落ちた）。台本の頭で `PlayerInput` を切る1行を足した。`input.press` は別の道（`InputCommand` に重ねる）なので、切っても効く。

## 手順 1. `Shooter.cs` を置き換える
**`Games/Sandbox/scripts/Shooter.cs`** を丸ごとこれにする:

```csharp
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Fire" を押すと、向いている前にプレハブ（既定は Shot）を出す。automatic なら、押している間撃ち続ける。
/// </summary>
/// <remarks>出す物はプレハブの名前で選ぶ（C# は「何を出すか」を知らない。中身は JSON）</remarks>
public sealed class Shooter : Behaviour
{
    public string fireAction = "Fire";
    public string prefab = "Shot";
    /// <summary>自分の中心から前へ、どれだけ離して出すか</summary>
    public float muzzle = 0.8f;
    /// <summary>次を撃てるまでのフレーム数（1フレーム ＝ 1/60 秒のゲームの時間。格闘の硬直と同じ数え方）</summary>
    public float cooldownFrames = 8.0f;
    /// <summary>true: 押している間、cooldownFrames ごとに撃ち続ける。false: 押した瞬間に1発</summary>
    public bool automatic = false;
    /// <summary>撃ったときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string fireSound = "shot";

    /// <summary>小数の引き算の端数で、撃つのが1回遅れないための許し（フレーム）</summary>
    const float Epsilon = 1e-3f;

    float cooldown;

    public override void Update()
    {
        cooldown -= Time.FrameDelta;

        InputAction fire = Input(fireAction);
        bool wantsFire = automatic ? fire.Down : fire.Pressed;
        bool ready = cooldown <= Epsilon;
        if (!wantsFire || !ready)
        {
            // 撃たずに過ぎた分は貯めない（次に押したとき、続けて2発出ないように）
            if (ready) { cooldown = 0.0f; }
            return;
        }

        Transform t = Transform;
        if (fireSound.Length > 0) { Audio.Play(fireSound, t.Position); }
        if (World.Instantiate(prefab, t.Position + t.Forward * muzzle, t.Rotation) is null)
        {
            Debug.LogError($"[Sandbox] Shooter: prefab \"{prefab}\" was not found");
            return;
        }
        // 上書きではなく足す。間隔が小数でも（スローでも）、過ぎた端数が次に回って平均の間隔が合う
        cooldown += cooldownFrames;
    }
}
```

## 手順 2. `Shot.cs` に揺れの強さの欄を足す
**`Games/Sandbox/scripts/Shot.cs`** の2か所。

### 2-a. `collectSound` の説明の前に足す
置き換え前:
```csharp
    /// <summary>取ったときに鳴らす音（画面の音なので場所なし）</summary>
```
置き換え後:
```csharp
    /// <summary>当たったときのカメラの揺れ（強さ 0〜1）。0 なら揺らさない（続けて撃つ弾は 0 に。揺れが足し算で止まらなくなる）</summary>
    public float hitShake = 0.25f;
    /// <summary>取ったときに鳴らす音（画面の音なので場所なし）</summary>
```

### 2-b. 揺らす所
置き換え前:
```csharp
        Camera.Shake(0.25f, 0.2f);
```
置き換え後:
```csharp
        if (hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
```

> 保存したら、ログに `error CS` が出ていないこと・`loaded 0 C# system(s) and 21 C# component(s)` が出ることを見る（C# が通っていないと、前の版のまま動く）。

## 手順 3. 弾のプレハブを作る
**新しいファイル** `Games/Sandbox/resources/prefabs/PlayerShot.json`:

```json
{
  "entities": [
    {
      "name": "PlayerShot",
      "components": {
        "Transform": {
          "scale": [ 0.25, 0.25, 0.25 ]
        },
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 1.0, 0.95, 0.6, 1.0 ]
        },
        "Collider": {
          "shape": "sphere",
          "radius": 0.6,
          "layer": "PlayerShot",
          "hits": [ "wall" ],
          "sweep": true
        },
        "Shot": {
          "speed": 36.0,
          "lifeSeconds": 1.5,
          "hitShake": 0.0
        },
        "EffectEmitter": {
          "effect": "shot_trail"
        }
      }
    },
    {
      "name": "Glow",
      "components": {
        "Transform": {
          "parent": "PlayerShot",
          "scale": [ 2.0, 2.0, 2.0 ]
        },
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 1.0, 0.7, 0.2, 0.5 ],
          "blend": "add"
        }
      }
    }
  ]
}
```
- `hits` に `wall` だけ。敵を足すときは、ここに敵の `layer` を足す（撃った本人の `player` は入れない）。
- `sweep: true` は、1回の更新で 0.6 m 進む弾が薄い物をすり抜けないように。

## 手順 4. シーンを直す
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`**。

> エディタで開いたまま手で書き換えたら、**Ctrl+S を押す前に読み直す**（Scene メニューの読み直し。押すと、エディタが持っている古い中身で上書きされる）。

### 4-a. `player` の `Shooter`
置き換え前:
```json
        "Shooter": {
          "cooldownFrames": 8,
          "fireAction": "Fire",
          "fireSound": "shot",
          "muzzle": 0.8,
          "prefab": "Shot"
        }
```
置き換え後:
```json
        "Shooter": {
          "automatic": true,
          "cooldownFrames": 8,
          "fireAction": "Fire",
          "fireSound": "shot",
          "muzzle": 0.8,
          "prefab": "PlayerShot"
        }
```

### 4-b. `wall2` に `Collider` を足す
置き換え前（`"name": "wall2"` の所）:
```json
          "position": [ -0.5, 0.0, 0.0 ],
          "rotation": [ 0.0, 90.0, 0.0 ],
          "scale": [ 1.0, 30.0, 0.09 ]
        },
```
置き換え後:
```json
          "position": [ -0.5, 0.0, 0.0 ],
          "rotation": [ 0.0, 90.0, 0.0 ],
          "scale": [ 1.0, 30.0, 0.09 ]
        },
        "Collider": {
          "center": [ 0.0, 0.0, 0.0 ],
          "enabled": true,
          "hits": [ "*" ],
          "layer": "wall",
          "movable": false,
          "shape": "obb",
          "size": [ 1.0, 1.0, 1.0 ],
          "solid": true
        },
```
形が `aabb` ではなく `obb` なのは、90 度回してあるため（`wall3` と同じ）。

### 4-c. `wall3` と `wall4` の `layer`（**2か所とも**）
置き換え前:
```json
          "hits": [ "*" ],
          "layer": "Default",
          "shape": "obb"
```
置き換え後:
```json
          "hits": [ "*" ],
          "layer": "wall",
          "shape": "obb"
```

## 手順 5. 自動テストの台本を足す
**新しいファイル** `Games/Sandbox/resources/tests/shooter_fire.json`:

```json
{
  "description": "全方位シューティング ③ 射撃: 押している間 8 フレームごとに撃つ・離すと止まる・弾は4つの壁で消える・左の壁でプレイヤーも止まる",
  "scene": "AL4_2_battle",
  "steps": [
    { "log": "no OS input in this test (a real mouse over the window would turn the player)" },
    { "do": "entity.set", "args": { "name": "player", "component": "PlayerInput", "value": { "enabled": false } } },
    { "wait": 0.1 },

    { "log": "hold Fire for 0.3667 s (22 updates): one shot per 8 frames = 3 shots" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -10, 0.5, 0 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.3667 } },
    { "wait": 0.4333 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "near": 0, "tolerance": 0.01 },
    { "expect": "entity.get", "args": { "name": "PlayerShot#2" } },
    { "expect": "entity.get", "args": { "name": "PlayerShot#3" } },
    { "expect": "entity.get", "args": { "name": "PlayerShot#4" }, "error": "not found" },
    { "screenshot": "logs/tests/shooter_fire.png" },

    { "log": "released: no more shots; the right wall stops them (25 m = 0.7 s, before lifeSeconds 1.5)" },
    { "wait": 0.15 },
    { "expect": "entity.get", "args": { "name": "PlayerShot#4" }, "error": "not found" },
    { "wait": 0.55 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "PlayerShot#2" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "PlayerShot#3" }, "error": "not found" },

    { "log": "the left wall (wall2) stops a shot" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -7.5, 0.5, 0 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ -1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.05 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "the far wall (wall) stops a shot" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 0, 0.5, 4.5 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0, 1 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.05 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "the near wall (wall4) stops a shot" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 0, 0.5, -4.5 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0, -1 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.05 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "the left wall stops the player too" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -12, 0.5, 0 ] } } },
    { "wait": 0.05 },
    { "do": "input.press", "args": { "action": "Move", "axis": [ -1, 0 ], "seconds": 0.5 } },
    { "wait": 0.55 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.0", "greater": -14.5 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.1", "near": 0.5, "tolerance": 0.02 }
  ]
}
```
- 22 回の更新で、撃つのは 0・8・16 回目の3発。数え間違い（9 回ごと・7 回ごと）でも4発目の有無や3発目で気づける長さにしてある。
- 壁までの時間を寿命（1.5 秒）より短くしてあるので、「寿命で消えた」と「壁で消えた」を取り違えない。

---

## 軽い解説
- **`Pressed` と `Down` の違い**: どちらも `InputCommand` システムが1か所で作った判定で、`Pressed` は押した更新だけ、`Down` は押している間ずっと true。RT はアナログだが、割り当てで「半分より握り込んだら押している」ボタンになっているので、`Shooter` は RT か J か AI かを知らない。
- **撃つ向き**: `Shooter` は `Transform.Forward` へ撃つ。同じ更新の中で `AimFacing` が先に向きを書いている（シーンで `Shooter` より前に並べてある）ので、狙った瞬間の向きに出る。
- **連射の速さを変える**のは `cooldownFrames` だけ。5 なら1秒に 12 発。

## 確かめ方
1. ビルドは要らない（C# は保存で入れ替わる）。ログに `error CS` が無いこと。
2. 自動テスト（`Games/Sandbox` で。**② の C++ を使うので、② を入れてからビルドした exe で**）:
   ```
   ..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
   ```
   `shooter_fire`・`shooter_aim`・`shooter_move` と、`Shooter` / `Shot` を使う `shoot_coin`・`audio` などが全部通ること。
3. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`（終了コード 0）。
4. 手で触る（ここはユーザー）: RT / J を押しっぱなしで撃ち続ける・離すと止まる・撃ちながら動ける・狙いを振ると弾の向きが付いてくる・壁で火花が出て消える・カメラが揺れ続けない・左の壁で止まる。

## 手引き・文書の直し
- `docs/guide/05_scripts.md` の見本の一覧: `Shooter`（撃つ）を「`Shooter`（撃つ。`automatic` で押している間撃ち続ける）」に。章の頭の日付を直し、`node project/tools/guide/build.mjs`。
- `docs/design/tests.md`: 台本の一覧に `shooter_move`・`shooter_aim`・`shooter_fire` を1行ずつ。「書くときのこつ」に1行:「**マウスの狙い（`Mouse.Aim`）を使うシーンの台本は、頭で `PlayerInput` の `enabled` を false にする**（台本の間も OS のマウスを読むので、結果が変わる。`input.press` は効く）」。
- `docs/history.md` に1行: 「2026-11-xx: Sandbox の `Shooter` に `automatic`（押している間撃ち続ける）・`Shot` に `hitShake`・プレハブ `PlayerShot`。`AL4_2_battle` の壁の `layer` を `wall` にそろえた」。
