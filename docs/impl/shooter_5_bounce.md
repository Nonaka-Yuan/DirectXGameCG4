# 全方位シューティング ⑤ 弾が壁で1回だけ跳ねる

場所: `Games/Sandbox` の弾（`Shot.cs` と `PlayerShot.json`）。**C++ は書かない。**
2026-11-25 に Claude が実装した（ユーザーが今回だけ任せた）。この手順書は、同じ物を自分で書くときの手順と、なぜそうしたかの記録。

## 決めたこと（2026-11-25 にユーザーと決めた）
| 当たった物 | どうなるか |
|---|---|
| 壁（1回目） | 跳ね返る |
| 壁（2回目） | 消える |
| 敵 | 跳ねる前でも後でも消える（敵では跳ねない） |

---

## 何を・なぜ（設計の要点）

### 1. 何回・どこで跳ねるかはデータに書く
`Shot` に2つの欄を足す。既定は「跳ねない」なので、`main` などの `Shot` プレハブは今までどおり。
```json
"Shot": { "bounces": 1, "bounceLayer": "wall", … }
```
跳ねる相手を**層の名前**で選ぶので、敵（`Enemy`）では跳ねない。「2回跳ねる弾」も数を変えるだけで作れる。

### 2. 跳ね返る向きは、光線で調べた壁の向きから計算する
当たりの `Hit` にも壁の向き（`Normal`）と位置（`Point`）が入っているが、`Point` は「だいたい・挙動の根拠にしない」と決めてある（`Api.cs` の `Hit`）。
弾は1回の更新で 0.6 m 進み、気づいたときには**壁の中**に居る。そこで、飛んできた道に沿って**壁だけに光線**を撃ち直し、正確な位置と向きを取る。

```
  飛んできた道     壁
  ●──────────▶│      ① 光線を、飛んできた道の手前から撃つ
              ╱│      ② 壁に触れる所まで弾を戻す
            ╱  │      ③ 向きを鏡のように折り返す
          ◀    │
```
折り返しは `Vector3.Reflect(向き, 壁の向き)` ＝ `d - 2(d・n)n`。

### 3. 光線をどこから撃つか
光線の始点が壁の中だと、壁の向きが取れない（光線の逆向きになる）。**最後に跳ねた所（か出た所）から飛んだ分だけ戻る**。その道は弾が実際に通った所なので、壁の中ではない。
出てすぐの弾だけは、出た所より `startBack`（0.8 m ＝ `Shooter` の `muzzle`）だけ余分に戻る。壁に張り付いて撃つと、弾は最初から壁の中に出るため。撃った人の中心は壁の外なので、そこまでなら戻ってよい。

### 4. 同じ壁に2回当たったことにならないか
ならない。`OnHitEnter` は**触れ始めたときだけ**呼ばれ、跳ねた直後の1回は `Stay`（触れたまま）になる。離れてからまた当たったときに、次の `Enter` が来る。

角では、1回の更新で2枚の壁に同時に当たる。1枚目で跳ね、2枚目が**まだ向かっている壁**なら2回目と数えて消える。跳ねたことで**もう離れていく壁**なら、当たったことにしない（壁どうしが重なっている所で、無駄に消えないように）。

角では、光線が**知らされた壁とは別の壁**を先に見つけることがある。そのまま向きに使うと、1枚目で別の壁の向きに跳ね、知らされた壁は「触れたまま」になって、弾が壁の中を抜けて外へ出る（作っている途中の台本で実際に起きた）。**光線の壁が知らされた壁と同じときだけ、光線の向きを使う。** 違うときは `Hit` の `Normal`（その壁との向き）を使う。

---

## 手順 1. `Shot.cs`
**`Games/Sandbox/scripts/Shot.cs`**

### 1-a. using
置き換え前:
```csharp
using EwanEngine;

namespace Sandbox;
```
置き換え後:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;
```

### 1-b. クラスの説明
置き換え前:
```csharp
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
```
置き換え後:
```csharp
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
/// bounces があれば、bounceLayer の物には、その回数だけ跳ね返る（次に当たったら消える）。
```

### 1-c. 欄
置き換え前:
```csharp
    float age;

```
置き換え後:
```csharp
    /// <summary>跳ね返る回数。0 なら跳ねない</summary>
    public int bounces = 0;
    /// <summary>跳ね返る相手の層（Collider の layer）。それ以外に当たったら、何回目でも消える</summary>
    public string bounceLayer = "wall";
    /// <summary>弾の半径（m）。壁に触れる所まで戻すのに使う（Collider の radius × scale）</summary>
    public float bounceRadius = 0.15f;
    /// <summary>出た所から、これだけ手前までは壁が無い（撃った人の中心まで。Shooter の muzzle）。壁に張り付いて撃つと、弾は壁の中に出るため</summary>
    public float startBack = 0.8f;

    float age;
    /// <summary>跳ね返った回数</summary>
    int bounced;
    /// <summary>出てから（跳ねてから）飛んだ距離。光線を、壁の無かった所から撃つため</summary>
    float travelled;
    /// <summary>この更新でもう跳ねた（角で2枚の壁に同時に当たったとき用）</summary>
    bool justBounced;

```

### 1-d. 当たったとき
置き換え前:
```csharp
        if(hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
```
置き換え後:
```csharp
        if(hitShake > 0.0f) { Camera.Shake(hitShake, 0.2f); }
        if (TryBounce(hit)) { return; }
```

### 1-e. 跳ね返る処理（`AddScore` の説明の前に足す）
置き換え前:
```csharp
    /// <summary>ScoreBoard を持つエンティティ全部に点を足す（Behaviour どうしは JSON の値でやり取りする）</summary>
```
置き換え後:
```csharp
    /// <summary>跳ね返れたら true。跳ねない相手・もう跳ね切ったときは false（消える）</summary>
    bool TryBounce(Hit hit)
    {
        if (bounces <= 0 || ReadString(hit.Other, "Collider", "layer") != bounceLayer) { return false; }
        Transform t = Transform;
        Vector3 forward = t.Forward;
        // 角で2枚の壁に同時に当たったとき: 跳ねたことでもう離れていく壁なら、当たったことにしない
        if (justBounced && Vector3.Dot(forward, hit.Normal) > 0.0f) { return true; }
        if (bounced >= bounces) { return false; }

        // 飛んできた道を、壁の無かった所まで戻って光線を撃ち直す（気づいたときには壁の中に居るので、当たりの位置は根拠にしない）
        float back = travelled + (bounced == 0 ? startBack : 0.0f);
        Vector3 origin = t.Position - forward * back;
        Vector3 normal = hit.Normal;
        float distance = back;
        if (Physics.Raycast(origin, forward, back + bounceRadius * 4.0f, bounceLayer, Entity) is RayHit ray)
        {
            distance = ray.Distance;
            // 角では、知らされた壁より手前に別の壁があることがある。その壁は自分の当たりで跳ねるので、ここでは向きを使わない
            if (ray.Entity.Id == hit.Other.Id) { normal = ray.Normal; }
        }
        // 地面の上だけで跳ねる
        normal.Y = 0.0f;
        if (normal.LengthSquared() < 1e-6f) { return false; }
        normal = Vector3.Normalize(normal);
        float into = -Vector3.Dot(forward, normal);
        if (into < 1e-3f) { return false; }

        // 弾の丸みが壁に触れる所まで戻す（浅い角度ほど手前）。飛んだ分より手前には戻さない
        float stop = Math.Clamp(distance - bounceRadius / into, 0.0f, distance);
        Vector3 reflected = Vector3.Reflect(forward, normal);
        t.Position = origin + forward * stop;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(reflected.X, reflected.Z));
        Transform = t;

        ++bounced;
        travelled = 0.0f;
        justBounced = true;
        return true;
    }

    /// <summary>ScoreBoard を持つエンティティ全部に点を足す（Behaviour どうしは JSON の値でやり取りする）</summary>
```

### 1-f. 文字を読む道具
置き換え前:
```csharp
    static int ReadInt(Entity entity, string component, string key)
```
置き換え後:
```csharp
    static string? ReadString(Entity entity, string component, string key)
    {
        string? json = entity.GetComponentJson(component);
        return json is null ? null : System.Text.Json.Nodes.JsonNode.Parse(json)?[key]?.GetValue<string>();
    }

    static int ReadInt(Entity entity, string component, string key)
```

### 1-g. 飛ぶ所
置き換え前:
```csharp
        Transform t = Transform;
        t.Position += t.Forward * (speed * Time.DeltaTime);
        Transform = t;
```
置き換え後:
```csharp
        justBounced = false;
        float step = speed * Time.DeltaTime;
        travelled += step;
        Transform t = Transform;
        t.Position += t.Forward * step;
        Transform = t;
```

## 手順 2. `PlayerShot` で跳ねるようにする
**`Games/Sandbox/resources/prefabs/PlayerShot.json`**
置き換え前:
```json
        "Shot": {
          "speed": 36.0,
```
置き換え後:
```json
        "Shot": {
          "bounces": 1,
          "bounceLayer": "wall",
          "speed": 36.0,
```

## 手順 3. 台本
### 3-a. 新しい台本
**新しいファイル** `Games/Sandbox/resources/tests/shooter_bounce.json`:
```json
{
  "description": "全方位シューティング ⑤ 弾の反射: 4つの壁で1回だけ跳ね返る・次に壁に当たると消える・斜めは鏡のように折り返す・跳ねた後でも敵に当たると消える・壁に張り付いて撃っても跳ねる・角で消える",
  "scene": "AL4_2_battle",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 0, 0.5, 9 ] } } },

    { "log": "right wall: comes back (yaw 90 -> -90), then the left wall ends it before lifeSeconds" },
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
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 0 },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "left wall (wall2)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -7.5, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ -1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.5 },
    { "wait": 1.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "far wall (wall): straight in, straight back; then the near wall ends it" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 6, 0.5, 4.5 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0, 1 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "less": 11.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "near": 6, "tolerance": 0.05 },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.2", "less": 5.5 },
    { "wait": 0.6 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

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
    { "wait": 0.9 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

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
    { "wait": 1.0 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "log": "into the corner: two walls, so it ends there and never leaves the arena" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 12.5, 0.5, -8.2 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 0.7071, -0.7071 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" }
  ]
}
```

### 3-b. `shooter_fire` から「弾は壁で消える」を抜く
弾は壁で消えなくなったので、`shooter_fire.json` は「押している間撃つ・離すと止まる・左の壁でプレイヤーが止まる」だけにする（壁で跳ねるのは `shooter_bounce` が見る）。

### 3-c. 台本が、手触りの調整で落ちないようにする
`player` の歩きの速さを 12.5 → 6.3 に変えると、距離を見ている台本が落ちた。**台本の頭で、その台本が使う値を決めておく**（`docs/design/tests.md` の「シーンの初期値に頼らない」）。
```json
{ "do": "entity.set", "args": { "name": "player", "component": "CommandMove", "value": { "speed": 12.5 } } }
```
`shooter_move`・`shooter_aim`・`shooter_fire`・`shooter_dodge` に足す。`shooter_dodge`・`shooter_dodge_roll` は `Dodge` の値（22・18・12・24）も決める。

---

## 軽い解説
- **`Vector3.Reflect`** は System.Numerics の関数で、エンジンと座標の決まりが違っても結果は同じ（回転ではなく、ただの計算なので）。回転を作るのは決まりどおり `Rotations`。
- **戻す距離が `bounceRadius / into`** なのは、浅い角度で当たるほど、丸い弾は手前で壁に触れるから（`into` は正面で 1、かすると 0 に近い）。
- **跳ねた更新でも1回ぶん進む**（`OnHitEnter` は `Update` の直前に呼ばれる）。壁にめり込んだ分は数えないので、跳ねるたびに最大 0.6 m だけ得をするが、見た目には分からない。

## 気をつけること
- **床も `layer` が `wall`**。弾は床より上（y = 0.5）を水平に飛ぶので当たらない。上下に飛ぶ弾を作るときは、床の層を分ける。
- 寿命（`lifeSeconds` 1.5 秒）は跳ねても延びない。広い場所では、2回目の壁に届く前に寿命で消えることがある。
- 跳ねた弾は撃った人をすり抜ける（`hits` に `player` が無いため）。

## 確かめ方
1. ログに `error CS` が無いこと（`loaded 0 C# system(s) and 23 C# component(s)`）。
2. `Games/Sandbox` で `EwanEditor.exe -game Sandbox -test resources/tests` が全部通る。
3. 起動テスト（終了コード 0）。
4. 手で触る: 壁に斜めに撃つと鏡のように跳ね、次の壁で消える。跳ねた弾が敵に当たると消える。

## 文書の直し
- `docs/design/tests.md` の台本の一覧に `shooter_bounce`。`shooter_fire` の行から「弾は4つの壁で消える」を抜く。
- `docs/guide/05_scripts.md` の `Shot`（飛ぶ・当たる・点を足す）に「`bounces` で壁で跳ね返る」。`node project/tools/guide/build.mjs`。
- `docs/history.md` に1行。
