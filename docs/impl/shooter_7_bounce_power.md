# 全方位シューティング ⑦ 跳ねるほど強くなる弾（3回まで・1回ごとに +1）

場所: `Games/Sandbox` の弾（`Shot.cs` と `PlayerShot.json`）。**C++ は書かない。**
2026-12-02 に Claude がこの手順書を作った（コードはユーザーが書く）。同じ中身を、捨てる写しのゲームで書いて、台本と起動テストが通るところまで確かめてある。

## 決めたこと（2026-12-02 にユーザーと決めた）
- このゲームは**反射を中心にする**。まっすぐ撃っても倒せるが、跳ね返して当てると得をする。
- 弾は**3回まで**跳ねる。4回目の壁で消える。
- 強さ（敵の体力を減らす量）は、**跳ねる前 1 → 1回 2 → 2回 3 → 3回 4**。敵の体力は 3 なので、2回跳ねた弾は1発で倒せる。
- 跳ねるごとに、弾の光の色と大きさを変えて、強くなったことを見せる。
- 盾を持つ敵は次の手順書（⑧ `docs/impl/shooter_8_shield_enemy.md`）。

| 跳ねた回数 | 強さ | 光の色 | 光の大きさ |
|---|---|---|---|
| 0 | 1 | 元の色（橙） | 2 |
| 1 | 2 | 少し赤紫へ | 2.67 |
| 2 | 3 | もっと赤紫へ | 3.33 |
| 3 | 4 | `poweredGlowColor`（赤紫） | 4（元の2倍） |

---

## 何を・なぜ（設計の要点）

### 1. 強さは「跳ねた回数」から毎回計算する
強さを別の変数に持って、跳ねるたびに足していく作りもある。ここでは**跳ねた回数（`bounced`。⑤で作った）から計算する**プロパティ `Power` にした。
```csharp
public int Power => damage + bounced * damagePerBounce;
```
- 覚える値が増えないので、「回数は 2 なのに強さは 4」のような食い違いが起きない。
- プロパティは保存されない（public なフィールドだけが保存される）。`Power` は Inspector に出ないが、`damage` と `damagePerBounce` を変えれば決まる。

### 2. 強さを見せるのは、子の `Glow` の色と大きさ
弾（`PlayerShot`）の見た目は、本体の小さい箱と、子の光る箱（`Glow`。`blend: add`）の2つ。目に付くのは `Glow` なので、そこを変える。
- **本体の大きさは変えない。** 当たりの大きさ（`Collider` の `radius` × `scale`）も一緒に変わってしまい、⑤で決めた `bounceRadius`（壁に触れる所まで戻す計算）とずれるため。`Glow` には当たりが無いので、大きくしても挙動は変わらない。
- 子は `Entity.FindChild("Glow")` で探す。プレハブを何発出しても、自分の子が見つかる（`Glow#2` を名前で探さなくてよい）。
- 色は `SetComponentJson("MeshRenderer", "{\"color\":[…]}")`。書いたキーだけが変わる（ほかの欄はそのまま）。
- 元の色と大きさは、**最初に跳ねたときに読んで覚える**。プレハブの色を変えても、手順書のコードを直さなくてよい。

### 3. 寿命を延ばす
3回跳ねると、場の幅（約 31 m）を何往復もする。今の寿命 1.5 秒（54 m）では、跳ね切る前に消えてしまう。`PlayerShot` の `lifeSeconds` を **3.0** にする（108 m。右の壁の近くから撃って、3回跳ねて4回目の壁で消えるまでが約 2.7 秒）。
寿命は「壁に当たらずに飛び続ける弾を消す」ための保険として残す。

### 4. ほかは変えない
- 跳ね返る仕組み（⑤）・敵の体力と復活（⑥）は、そのまま使う。`Shot` が敵に渡す量が `damage` から `Power` に変わるだけ。
- `main` シーンの `Shot` プレハブは `bounces` が 0 なので、強さはいつも 1 のまま。

---

## 手順 1. `Shot.cs` に欄を足す
**`Games/Sandbox/scripts/Shot.cs`**

置き換え前:
```csharp
    /// <summary>当たった敵（Enemy）の体力を減らす量</summary>
    public int damage = 1;
```
置き換え後:
```csharp
    /// <summary>当たった敵（Enemy）の体力を減らす量（跳ねる前）</summary>
    public int damage = 1;
    /// <summary>1回跳ねるごとに damage に足す量</summary>
    public int damagePerBounce = 1;
    /// <summary>跳ね切ったときの光（子の glowName）の色。跳ねるごとに、元の色からこの色へ近づく</summary>
    public Vector4 poweredGlowColor = new(1.0f, 0.15f, 0.55f, 0.9f);
    /// <summary>跳ね切ったときの光の大きさ（元の何倍か）</summary>
    public float poweredGlowScale = 2.0f;
    /// <summary>強さを見せる子の名前（プレハブの中の名前）。空なら見せない</summary>
    public string glowName = "Glow";
```

## 手順 2. 敵に渡す量を `Power` にする
同じファイルの `OnHitEnter` の中。

置き換え前:
```csharp
        hit.Other.GetComponent<Enemy>()?.TakeDamage(damage);
```
置き換え後:
```csharp
        hit.Other.GetComponent<Enemy>()?.TakeDamage(Power);
```

## 手順 3. 跳ねたら光を変える
同じファイルの `TryBounce` の最後。

置き換え前:
```csharp
        ++bounced;
        travelled = 0.0f;
        justBounced = true;
        return true;
    }
```
置き換え後（`ShowPower();` の1行と、`TryBounce` の後ろに `Power`・`ShowPower`・`ReadColor` を足す）:
```csharp
        ++bounced;
        travelled = 0.0f;
        justBounced = true;
        ShowPower();
        return true;
    }

    /// <summary>今の強さ（敵の体力を減らす量）。跳ねるごとに上がる</summary>
    public int Power => damage + bounced * damagePerBounce;

    /// <summary>光の元の色と大きさ（最初に跳ねたときに覚える）</summary>
    Vector4 glowColor;
    Vector3 glowScale;
    bool glowRead;

    /// <summary>跳ねた回数に合わせて、光の色と大きさを変える（見た目だけ）</summary>
    void ShowPower()
    {
        if (glowName.Length == 0 || Entity.FindChild(glowName) is not Entity glow) { return; }
        if (!glowRead)
        {
            glowColor = ReadColor(glow);
            glowScale = glow.Transform.Scale;
            glowRead = true;
        }
        float t = bounces > 0 ? Math.Clamp((float)bounced / bounces, 0.0f, 1.0f) : 1.0f;
        Vector4 c = Vector4.Lerp(glowColor, poweredGlowColor, t);
        glow.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
        Transform g = glow.Transform;
        g.Scale = glowScale * (1.0f + (poweredGlowScale - 1.0f) * t);
        glow.Transform = g;
    }

    static Vector4 ReadColor(Entity entity)
    {
        string? json = entity.GetComponentJson("MeshRenderer");
        if (json is null || System.Text.Json.Nodes.JsonNode.Parse(json)?["color"] is not System.Text.Json.Nodes.JsonArray a || a.Count < 4) { return Vector4.One; }
        return new Vector4(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>(), a[3]!.GetValue<float>());
    }
```

ついでに、ファイルの頭の説明の2行目を直しておく。

置き換え前:
```csharp
/// bounces があれば、bounceLayer の物には、その回数だけ跳ね返る（次に当たったら消える）。
```
置き換え後:
```csharp
/// bounces があれば、bounceLayer の物には、その回数だけ跳ね返る（次に当たったら消える）。跳ねるごとに強くなる（Power）。
```

> 保存したら、ログに `error CS` が無いこと・`reloaded scripts` を見る。

## 手順 4. 弾のプレハブ
**`Games/Sandbox/resources/prefabs/PlayerShot.json`** の `Shot`:

置き換え前:
```json
          "bounces": 1,
          "bounceLayer": "wall",
          "speed": 36.0,
          "lifeSeconds": 1.5,
```
置き換え後:
```json
          "bounces": 3,
          "bounceLayer": "wall",
          "speed": 36.0,
          "lifeSeconds": 3.0,
```

## 手順 5. 台本
### 5-a. `shooter_bounce.json` を3回跳ねる形にする
「2回目の壁で消える」を前提にしていたので、丸ごと置き換える。変わる所:
- 最初の例（右の壁）で、右 → 左 → 右と3回跳ね、4回目の壁で消える（寿命の 3 秒より先）ことを見る。
- ほかの例は、1回目の跳ね方だけを見て、`entity.destroy` で弾を消して次へ進む（消えるまで待つと、1つの例に 3 秒かかるため）。
- 角に撃つ例は、2枚の壁で2回跳ねて戻ってくる（前は消えていた）。場外へ抜けないことを見る。

**`Games/Sandbox/resources/tests/shooter_bounce.json`**（全部置き換え）:
```json
{
  "description": "全方位シューティング ⑤⑦ 弾の反射: 4つの壁で跳ね返る・3回跳ねて、4回目の壁で消える（寿命より先に）・斜めは鏡のように折り返す・跳ねた後でも敵に当たると消える・壁に張り付いて撃っても跳ねる・角に撃っても場外へ抜けない",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 0, 0.5, 9 ] } } },

    { "log": "right wall, left wall, right wall (yaw 90 -> -90 -> 90 -> -90), then the 4th wall ends it before lifeSeconds (3 s)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 8.8, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 15.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition", "near": [ 10.5, 0.5, -4 ], "tolerance": 1.5 },
    { "wait": 1.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "greater": -15.5 },
    { "wait": 0.9 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 0 },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "left wall (wall2)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -7.5, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ -1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "greater": -15.5 },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },

    { "log": "far wall (wall): straight in, straight back" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 6, 0.5, 4.5 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0, 1 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "less": 11.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "near": 6, "tolerance": 0.05 },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "less": 5.5 },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },

    { "log": "near wall (wall4), at 45 degrees: yaw 135 -> 45 (the x part goes on, the z part turns)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -4, 0.5, -7 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0.7071, -0.7071 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 45, "tolerance": 46 },
    { "wait": 0.15 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation", "near": [ 0, 45, 0 ], "tolerance": 1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "greater": -11.2 },
    { "screenshot": "logs/tests/shooter_bounce.png" },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },

    { "log": "after a bounce, an enemy still ends the shot (it stands behind the player)" },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 3, 0.5, -4 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 8.8, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 0, 0.5, 9 ] } } },

    { "log": "pressed against the right wall, the shot comes out inside the wall: it still bounces at an angle (yaw 45 -> -45)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 15.1, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0.7071, 0.7071 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation", "near": [ 0, -45, 0 ], "tolerance": 1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 15.5 },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },

    { "log": "into the corner: two walls at once, it comes back out (yaw 135 -> -45) and stays inside the arena until it ends" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 12.5, 0.5, -8.2 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0.7071, -0.7071 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -45, "tolerance": 1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 15.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "greater": -11.5 },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "greater": -15.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "less": 11.5 },
    { "wait": 2.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" }
  ]
}
```

### 5-b. `shooter_hit_enemy.json`
置き換え前:
```json
    { "log": "it bounces on the right wall once and ends at the left wall" },
    { "wait": 1.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
```
置き換え後:
```json
    { "log": "it bounces on the right wall and comes back (it would bounce 3 times, so end it here)" },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },
```

### 5-c. 新しい台本
**新しいファイル** `Games/Sandbox/resources/tests/shooter_bounce_power.json`:
```json
{
  "description": "全方位シューティング ⑦ 跳ねるほど強い: 跳ねる前は 1・1回跳ねると 2・2回で 3（体力 3 の敵を1発で倒す）・跳ねるごとに光の色と大きさが変わる",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },

    { "log": "straight: 1 damage" },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 4, 0.5, -4 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -2, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 2 },

    { "log": "one bounce (the enemy stands behind the player): 2 damage, and the glow has changed" },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Enemy", "value": { "hp": 3 } } },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 3, 0.5, -4 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 8.8, 0.5, -4 ] } } },
    { "wait": 0.05 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.MeshRenderer.color", "near": [ 1, 0.7, 0.2, 0.5 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.Transform.scale", "near": [ 2, 2, 2 ], "tolerance": 0.001 },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.MeshRenderer.color", "near": [ 1, 0.5167, 0.3167, 0.6333 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.Transform.scale", "near": [ 2.6667, 2.6667, 2.6667 ], "tolerance": 0.001 },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "components.Enemy.hp", "equals": 1 },

    { "log": "two bounces (right wall, left wall): 3 damage, one shot is enough" },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Enemy", "value": { "hp": 3 } } },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 0, 0.5, 9 ] } } },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 1.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": -3 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 3, 0.5, -4 ] } } },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "error": "not found" },
    { "screenshot": "logs/tests/shooter_bounce_power.png" }
  ]
}
```
- 1回跳ねる例は、敵をプレイヤーの**後ろ**に置き、右の壁で跳ねて戻ってきた弾で当てる（弾はプレイヤーには当たらない）。
- 2回跳ねる例は、弾が左の壁で跳ねた後に敵を道へ動かす（先に置くと、1回目の後で当たってしまう）。
- 光の色の値（`0.5167` など）は、元の色 `[1, 0.7, 0.2, 0.5]` から `poweredGlowColor` へ 1/3 進んだ所。

---

## 軽い解説
- **`Vector4.Lerp(a, b, t)`**: a から b へ t（0〜1）の割合で進んだ値。`t = 跳ねた回数 / bounces` なので、跳ね切ったときにちょうど `poweredGlowColor` になる。
- **`FormattableString.Invariant($"…")`**: 小数を、国の設定によらず `0.5` の形で書く（国によっては `0,5` になり、JSON として読めなくなる）。
- **`Transform g = glow.Transform; … glow.Transform = g;`**: `Transform` は値（struct）なので、取り出して直して書き戻す（`Shot` の動きと同じ）。子の `Transform` は親から見た値。

## 気をつけること
- **台本の `input.press` は、名前を省くと「`InputCommand` を持つ最初の物」に入る。** 次の ⑧ で敵にも `InputCommand` を付けるので、盾の敵を出す台本では `"name": "player"` を付ける（`shooter_test` シーンには盾の敵が居ないので、今までの台本はそのままでよい）。
- 強さを変えたいときは、`PlayerShot.json` の `Shot` に `damage`・`damagePerBounce` を書く（書かなければ 1 と 1）。「跳ねないと弱い」なら `damage: 0` もできる（跳ねない弾が当たっても体力は減らない）。
- 跳ねる回数を増やしたら、`lifeSeconds` も見直す（跳ね切る前に寿命で消えないように）。
- 光の色は `Glow` に書くので、`Glow` を消したり名前を変えたりしたら、`Shot` の `glowName` も合わせる（見つからなければ何もしない）。

## 確かめ方
1. ログに `error CS` が無いこと。
2. `Games/Sandbox` で自動テスト:
```powershell
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
```
   終了コード 0。`shooter_bounce_power` が通ること。Development でも。
3. 起動テスト（`-scene AL4_2_battle -smoke -frames 120 -screenshot logs/smoke.png`。終了コード 0）。
4. 手で触る: 壁に撃つと、跳ねるごとに光が赤紫になって大きくなる。2回跳ねた弾は、敵を1発で消す。

## 文書の直し
- `docs/design/tests.md` の台本の一覧:
  - `shooter_bounce` の説明を「弾は4つの壁で跳ね返る・3回跳ねて4回目の壁で消える（寿命より先に）・斜めは鏡のように・跳ねた後でも敵で消える・壁に張り付いて撃っても跳ねる・角に撃っても場外へ抜けない」に。
  - `shooter_bounce_power` を足す: 「全方位シューティング: 跳ねるほど強い（跳ねる前 1・1回 2・2回 3 で体力 3 の敵を1発）・跳ねるごとに光の色と大きさが変わる」。
- `docs/guide/05_scripts.md` の見本の一覧: `Shot` の説明を「飛ぶ・当たる・点を足す。`bounces` で壁で跳ね返り、跳ねるごとに強くなる（`damagePerBounce`）」に。`node project/tools/guide/build.mjs`。
- `docs/history.md` に1行: 「2026-12-02: 全方位シューティングは反射を中心にする（ユーザーと決めた）。弾は3回まで跳ね、跳ねるごとに強くなる（Sandbox の `Shot` の `damagePerBounce`・`Power`・光の色と大きさ。`docs/impl/shooter_7_bounce_power.md`）」。
