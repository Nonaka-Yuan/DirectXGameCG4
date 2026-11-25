# 全方位シューティング ⑥ 敵（3発で消えて、1秒後に復活する・右半分に 8 体）

場所: `Games/Sandbox`。**C++ は書かない。** 2026-11-25 に Claude が実装した（ユーザーが今回だけ任せた）。この手順書は、同じ物を自分で書くときの手順と、なぜそうしたかの記録。

## 決めたこと（2026-11-25 にユーザーと決めた）
- 弾が **3 発**当たると消える。
- 消えて **1 秒後**に、同じ場所に体力 3 で復活する。
- フィールドの**右半分だけに 8 体**。

---

## 何を・なぜ（設計の要点）

### 1. 敵をプレハブにする
8 体を1つずつシーンに書くと、体力や色を変えるたびに 8 か所直すことになる。**`Enemy` プレハブ**を作り、シーンには**場所だけ**を書く（`docs/design/prefab.md`）。復活も「同じプレハブをもう一度出す」で済む。

### 2. 消すのは本当に消す（隠さない）
「見えなくして当たりを切り、戻す」作りも考えたが、`MeshRenderer` に「見せない」の欄が無い（足すならエンジンの C++）。地面の下へ動かして隠すと、消えている敵の AI などが動き続け、後で困る。
そこで **`Destroy` して、`World.Instantiate` で出し直す**。敵が消えている間は、何も無い。

### 3. 復活を数えるのは別の物（`EnemyRespawner`）
消えた敵は、自分の復活を数えられない。シーンに1つ置く `EnemyRespawner`（空のエンティティに付けた C#）が「どのプレハブを・どこに・あと何秒で」を覚える。

```
弾 ──TakeDamage──▶ Enemy（体力）──体力が 0──▶ EnemyRespawner（秒を数える）──Instantiate──▶ 新しい Enemy
```
- **弾は敵の体力の減らし方を知らない。** `Shot` は `damage` を渡すだけ。
- **敵は復活のしかたを知らない。** 「この場所に、この秒で」と頼んで消える。

### 4. 復活する場所にプレイヤーが居たら待つ
敵は `solid` で動かないので、プレイヤーの中に出ると、プレイヤーが**下へ押されて床を抜けて落ちる**（作っている途中に、待たないようにして試すと y = -7.4 まで落ちた）。出る所の周り（`clearRadius`）に歩く物（`CharacterBody`）が居る間は待つ。
当たり（`Physics.OverlapSphere`）ではなく**位置**で調べるのは、回避の無敵の間は `player` の `Collider` が切れていて、当たりでは見つからないため。

### 5. 台本用のシーンを分ける（`shooter_test`）
これまでの台本は `AL4_2_battle` をそのまま使っていたので、敵を置く・歩きの速さを変える、といった**作りかけの変更で落ちる**。台本は「壁・プレイヤー・敵1体」だけの `shooter_test` シーンを使う。`AL4_2_battle` は自由に変えてよい。

---

## 手順 1. 敵のスクリプト
**新しいファイル** `Games/Sandbox/scripts/Enemy.cs`:
```csharp
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 敵の体力。当てた側（Shot）が <see cref="TakeDamage"/> を呼ぶ。体力が 0 になると消え、EnemyRespawner に復活を頼む。
/// </summary>
public sealed class Enemy : Behaviour
{
    public int hp = 3;
    /// <summary>消えてから復活するまでの秒。0 なら復活しない</summary>
    public float respawnSeconds = 1.0f;
    /// <summary>復活で出すプレハブ（自分の元になった物）</summary>
    public string prefab = "Enemy";

    public void TakeDamage(int damage)
    {
        // 1回の更新に2発当たっても、消えるのは1回（消す予約は更新の最後に効く）
        if (hp <= 0) { return; }
        hp -= damage;
        if (hp > 0) { return; }

        if (respawnSeconds > 0.0f) { RequestRespawn(); }
        Entity.Destroy();
    }

    void RequestRespawn()
    {
        foreach (Entity entity in World.Query("EnemyRespawner"))
        {
            if (entity.GetComponent<EnemyRespawner>() is not EnemyRespawner respawner) { continue; }
            respawner.Schedule(prefab, Transform, respawnSeconds);
            return;
        }
        Debug.LogError($"[Sandbox] Enemy: {Entity.Name} cannot come back (no EnemyRespawner in the scene)");
    }
}
```

## 手順 2. 復活を数えるスクリプト
**新しいファイル** `Games/Sandbox/scripts/EnemyRespawner.cs`:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>消えた敵を、頼まれた秒の後に同じ場所へ出し直す。シーンに1つ置く</summary>
/// <remarks>待っている敵は保存されない（スクリプトの入れ替えで忘れる。再生し直せば元の数から始まる）</remarks>
public sealed class EnemyRespawner : Behaviour
{
    /// <summary>
    /// 出す所からこの距離（m・地面の上）に歩く物（CharacterBody）が居る間は、出さずに待つ。重なって出ると、押されて床を抜けるため。
    /// 箱の角どうし（0.7 + 0.7）に、出た更新で動く分（回避で 0.37）を足した値より大きくする
    /// </summary>
    public float clearRadius = 2.0f;

    sealed class Pending
    {
        public required string Prefab;
        public Transform Transform;
        public float SecondsLeft;
    }

    readonly List<Pending> waiting = new();

    public void Schedule(string prefab, Transform transform, float seconds)
    {
        waiting.Add(new Pending { Prefab = prefab, Transform = transform, SecondsLeft = seconds });
    }

    public override void Update()
    {
        // 後ろから回す（出した物を、回しながら消すため）
        for (int i = waiting.Count - 1; i >= 0; --i)
        {
            Pending pending = waiting[i];
            pending.SecondsLeft -= Time.DeltaTime;
            if (pending.SecondsLeft > 0.0f) { continue; }
            if (IsOccupied(pending.Transform.Position)) { continue; }

            waiting.RemoveAt(i);
            if (World.Instantiate(pending.Prefab, pending.Transform.Position, pending.Transform.Rotation) is not Entity entity)
            {
                Debug.LogError($"[Sandbox] EnemyRespawner: prefab \"{pending.Prefab}\" was not found");
                continue;
            }
            // 大きさを変えて置いた敵は、その大きさで戻す
            entity.Transform = pending.Transform;
        }
    }

    /// <summary>歩く物が近くに居るか。当たり（Physics）で調べないのは、回避の無敵の間は当たりが切れているため</summary>
    bool IsOccupied(Vector3 position)
    {
        foreach (Entity body in World.Query("CharacterBody"))
        {
            Vector3 d = body.Transform.Position - position;
            if (d.X * d.X + d.Z * d.Z < clearRadius * clearRadius) { return true; }
        }
        return false;
    }
}
```

## 手順 3. 弾が体力を減らす
**`Games/Sandbox/scripts/Shot.cs`** の2か所。

### 3-a. 欄
置き換え前:
```csharp
    /// <summary>跳ね返る回数。0 なら跳ねない</summary>
```
置き換え後:
```csharp
    /// <summary>当たった敵（Enemy）の体力を減らす量</summary>
    public int damage = 1;
    /// <summary>跳ね返る回数。0 なら跳ねない</summary>
```

### 3-b. 当たったとき
置き換え前:
```csharp
        if (TryBounce(hit)) { return; }
```
置き換え後:
```csharp
        if (TryBounce(hit)) { return; }
        hit.Other.GetComponent<Enemy>()?.TakeDamage(damage);
```

> 保存したら、ログに `error CS` が無いこと・`loaded 0 C# system(s) and 25 C# component(s)` を見る。

## 手順 4. 敵のプレハブ
**新しいファイル** `Games/Sandbox/resources/prefabs/Enemy.json`。見た目と当たりは、シーンに置いてあった `Enemy` のまま:
```json
{
  "entities": [
    {
      "name": "Enemy",
      "components": {
        "Transform": {
          "position": [ 0.0, 0.5, 0.0 ]
        },
        "MeshRenderer": {
          "blend": "normal",
          "color": [ 0.890295, 0.0525913, 0.0525913, 1.0 ],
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
        "Enemy": {
          "hp": 3,
          "prefab": "Enemy",
          "respawnSeconds": 1.0
        }
      }
    }
  ]
}
```

## 手順 5. シーンに置く
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`**。今の `Enemy` のエンティティを丸ごと、次の 9 つに替える（エディタを開いたまま手で書き換えたら、Ctrl+S の前に読み直す）:
```json
    {
      "name": "Enemy",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 4.65, 0.5, 0.0 ] } }
    },
    {
      "name": "Enemy2",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 8.0, 0.5, 5.0 ] } }
    },
    {
      "name": "Enemy3",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 8.0, 0.5, -5.0 ] } }
    },
    {
      "name": "Enemy4",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 12.0, 0.5, 0.0 ] } }
    },
    {
      "name": "Enemy5",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 4.5, 0.5, 7.5 ] } }
    },
    {
      "name": "Enemy6",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 4.5, 0.5, -7.5 ] } }
    },
    {
      "name": "Enemy7",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 12.5, 0.5, 7.5 ] } }
    },
    {
      "name": "Enemy8",
      "prefab": "Enemy",
      "components": { "Transform": { "position": [ 12.5, 0.5, -7.5 ] } }
    },
    {
      "name": "EnemyRespawner",
      "components": { "EnemyRespawner": { "clearRadius": 2.0 } }
    },
```
- 敵を足すのは、エディタの Assets の `Enemy` をダブルクリックかドラッグ。
- `EnemyRespawner` はシーンに1つ。忘れると、敵が消えたときに問題（`no EnemyRespawner in the scene`）が出る。

## 手順 6. 台本用のシーンと台本
### 6-a. 台本用のシーン
`AL4_2_battle.json` を写して `Games/Sandbox/resources/scenes/shooter_test.json` を作り、次のように変える。
- 敵は `Enemy`（4.65, 0.5, 0）と `EnemyRespawner` だけ残す。
- 画面の文字（`UIdodge`・`UIshot`）を消す。
- `player` の `CommandMove` の `speed` を 12.5 に。

`shooter_*.json` の台本は、全部 `"scene": "shooter_test"` にする。

### 6-b. `shooter_hit_enemy` に、1発では消えないことを足す
敵が残っていることを見ている行の下に:
```json
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 2 },
```

### 6-c. 新しい台本
**新しいファイル** `Games/Sandbox/resources/tests/shooter_enemy_respawn.json`:
```json
{
  "description": "全方位シューティング ⑥ 敵: 3発で消える・1秒後に同じ場所に体力 3 で復活する・大きさもそのまま・復活する所にプレイヤーが居る間は待つ",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 4, 0.5, -4 ], "scale": [ 1.2, 1, 1.2 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -2, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },

    { "log": "three shots (updates 0, 8, 16): the first one takes 1 hp" },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.3 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 2 },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 1 },
    { "wait": 0.2 },
    { "log": "the third one ends it" },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "0.75 s later it is still gone; after 1 s it is back, same place and size, hp 3" },
    { "wait": 0.75 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "error": "not found" },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "worldPosition", "near": [ 4, 0.5, -4 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Transform.scale", "near": [ 1.2, 1, 1.2 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 3 },

    { "log": "the new one can be shot too; while the player stands there it does not come back" },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.3 } },
    { "wait": 0.6 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "error": "not found" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 4, 0.5, -4 ] } } },
    { "log": "even while the player is invincible (its collider is off)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Collider", "value": { "enabled": false } } },
    { "wait": 1.0 },
    { "do": "entity.set", "args": { "name": "player", "component": "Collider", "value": { "enabled": true } } },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ 4, 0.5, -4 ], "tolerance": 0.05 },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -2, 0.5, -4 ] } } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 3 }
  ]
}
```

---

## 軽い解説
- **`GetComponent<Enemy>()?.TakeDamage(damage)`**: 相手が敵でなければ（壁や箱なら）何も起きない。`Shot` は `main` の弾でもあるが、`main` に `Enemy` は居ないので今までどおり。
- **`Destroy` は予約**で、その更新の最後に効く。だから `TakeDamage` の中で `hp <= 0` を見て、同じ更新の2発目を無視する。
- **`Transform` をまるごと渡す**のは、場所・向き・大きさの3つが要るため。`Instantiate` は場所と向きしか受け取らないので、大きさは出した後に書く。

## 気をつけること
- 復活した敵は**プレハブの値**から始まる。置いた敵ごとに変えた `hp` などは、復活すると 3 に戻る（場所・向き・大きさは残る）。
- 復活した敵の名前は変わることがある（`Enemy#2` など。`docs/design/prefab.md`）。名前で探さず、`World.Query("Enemy")` で探す。
- 敵を大きくするときは、`EnemyRespawner` の `clearRadius` も大きくする（重なって出ると、プレイヤーが床を抜ける）。
- 弾の当たりは箱（`obb`）のまま。見た目の球に合わせるなら、プレハブの `Collider` を `sphere`・`radius` 0.5 に。

## 確かめ方
1. ログに `error CS` が無いこと。
2. `Games/Sandbox` で `EwanEditor.exe -game Sandbox -test resources/tests` が全部通る。
3. 起動テスト（`-scene AL4_2_battle`。終了コード 0）と、撮った絵で 8 体が右半分に居ること。
4. 手で触る: 3 発で消え、1 秒で戻る。消えた所に立っている間は戻らない。

## 文書の直し
- `docs/design/tests.md`: 台本の一覧に `shooter_enemy_respawn`、「全方位シューティングの台本は `shooter_test` シーンを使う」を1行。
- `docs/guide/05_scripts.md`: 見本の一覧に `Enemy`・`EnemyRespawner`。`node project/tools/guide/build.mjs`。
- `docs/history.md` に1行。
