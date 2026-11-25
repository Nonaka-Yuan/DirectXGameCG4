# 全方位シューティングのプレイヤー ④ 回避

場所: `Games/Sandbox` のシーン `AL4_2_battle`。③ と `Mouse.Left` が済んでいること。

この回は **C++ を書かない**。C#（新しいスクリプト2つと、`AimFacing`・`Shooter` の直し）・シーンの JSON・台本だけ。

## 決めたこと（2026-11-24 にユーザーと決めた）
| 決めること | 答え |
|---|---|
| 押したとき | LT / Space を押した瞬間に1回。移動の入力がある方へ素早く動く |
| 移動の入力が無いとき | **狙っている向きへ** |
| 無敵 | **出始めの一部だけ** |
| 回避中の射撃 | **撃てない**（押しっぱなしなら、終わると撃ち始める） |
| 続けて回避 | **待ち時間**（終わってから数える） |

数は全部フレームで JSON に書く（`docs/design/time.md`。格闘の発生・硬直と同じ数え方）。始めの値は次のとおり。手触りを見て変える。

| キー | 値 | 意味 |
|---|---|---|
| `speed` | 22 | 回避の速さ（m/秒）。歩きは 12.5 |
| `durationFrames` | 18 | 回避の長さ（0.3 秒。6.6 m 動く） |
| `invincibleFrames` | 12 | 押してから無敵の長さ |
| `cooldownFrames` | 24 | 終わってから次を出せるまで（0.4 秒） |

---

## 何を・なぜ（設計の要点）

### 1. 動かすのは `Move`（残る勢いの `SetVelocity` ではない）
`CharacterBody` には2つの速さがある（`docs/design/character.md`）。
- `Move`: **この更新だけ**動く。言わなければ止まる。
- `SetVelocity`: 残り続ける勢い。`drag` で減る（ノックバック・ジャンプ）。

回避は「何フレームで何 m 動くか」を決めたいので `Move` を使う。`SetVelocity` だと、動く距離が `drag` の値で変わってしまう。どちらも `CharacterBody` が壁を解くので、速くても壁を抜けない。

### 2. 歩きを止めて、次の更新から動き出す
回避の間に歩き（`CommandMove`）も動くと、2つの速さが足される。`CommandMove` の `enabled` を false にして止める（`MoveRunner` の攻撃と同じやり方）。

`"systems"` の順は `CommandMove` → `Behaviours` なので、**押した更新では、もう歩きの分が頼まれた後**。その更新で回避も動かすと、1回だけ 12.5 + 22 = 34.5 m/秒になる。そこで**回避は次の更新から動き出す**（押した更新は歩きの速さで動く）。遅れは 1/60 秒。

| 更新 | `CommandMove` | `Dodge` |
|---|---|---|
| 0（押した） | 歩く | 始める: 歩きを止める・無敵にする・射撃を止める |
| 1〜12 | 止まっている | 動く（12 で無敵が終わる） |
| 13〜18 | 止まっている | 動く（18 で終わり、歩きと射撃を戻す） |
| 19 | 歩く | 待ち時間を数え始める |

無敵は更新 0 から効く（当たりの `Collision` は `Behaviours` より後に回る）ので、0〜11 の 12 回ぶん当たらない。

### 3. 無敵は `Collider` を切る
`Collider` の `enabled` を false にすると、敵の弾はすり抜ける。**`CharacterBody` は自分の `enabled` を見ない**ので、床も壁も抜けない（`character.md` の決まり。このための決まり）。

敵の側に「無敵かどうか」を調べさせる形にしなかったのは、弾・敵・罠と当てる側が増えるたびに書き忘れるため。

### 4. 射撃を止めるのは `Dodge` の側
`Shooter` に「回避中か」を調べさせると、`Shooter` が `Dodge` を知らないと動かなくなる（`main` の `Box` には `Dodge` が無い）。
`Shooter` には「止められている」という札（`Blocked`）だけを足し、**止めたい側が立てる**。あとで「のけぞり中は撃てない」を足すときも、`Shooter` は変えずに済む。
`Blocked` は**プロパティ**にする。保存されるのは public のフィールドだけなので、シーンの JSON に残らず、スクリプトの入れ替えで自然に戻る。

### 5. 途中で入れ替わっても戻る
`CommandMove` と `Collider` の `enabled` は**保存される値**。回避の途中でスクリプトが入れ替わると、`Dodge` の「回避中」は消えるのに、止めた `enabled` だけが残り、**歩けず無敵のまま**になる。
そこで `Start`（入れ替わった後にも呼ばれる）で両方を true に戻す。つまり **`player` の `CommandMove` と `Collider` の `enabled` は `Dodge` が持つ**。

### 6. カメラ基準の計算を1か所に
「2軸の入力 → 地面の向き」の計算は `AimFacing` にもう書いてある。同じ物を2つ書かないよう、`CameraPlane` に出して、両方が使う。

---

## 手順 1. カメラ基準の計算を出す
**新しいファイル** `Games/Sandbox/scripts/CameraPlane.cs`:

```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>2軸の入力（x が右・y が画面の奥）を、使っているカメラから見た地面の向きに直す。CommandMove と同じ決まり</summary>
public static class CameraPlane
{
    /// <summary>地面の向き（Y は 0）。長さは入力のまま</summary>
    public static Vector3 ToWorld(Vector2 axis)
    {
        // カメラの前を地面に落とす（真下を向いたカメラなら世界の奥 +Z）
        Vector3 f = Camera.Forward;
        Vector2 forward = new(f.X, f.Z);
        forward = forward.LengthSquared() > 1e-6f ? Vector2.Normalize(forward) : Vector2.UnitY;
        // 左手系（+X が右・+Y が上・+Z が奥）では、前 (x, z) の右は (z, -x)
        Vector2 right = new(forward.Y, -forward.X);
        Vector2 d = right * axis.X + forward * axis.Y;
        return new Vector3(d.X, 0.0f, d.Y);
    }
}
```

## 手順 2. `AimFacing` がそれを使う
**`Games/Sandbox/scripts/AimFacing.cs`**

置き換え前:
```csharp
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
```
置き換え後:
```csharp
        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Vector3 dir = CameraPlane.ToWorld(aim);
        Transform t = Transform;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(dir.X, dir.Z));
        Transform = t;
```
`Atan2` の2つ目が `dir.Y` から **`dir.Z`** に変わる（`Vector2` から `Vector3` になったため）。

## 手順 3. `Shooter` に「止められている」札を足す
**`Games/Sandbox/scripts/Shooter.cs`** の2か所。

### 3-a. プロパティ
置き換え前:
```csharp
    /// <summary>小数の引き算の端数で、撃つのが1回遅れないための許し（フレーム）</summary>
```
置き換え後:
```csharp
    /// <summary>ほかの部品（回避など）が撃つのを止めている。プロパティなので保存されない（入れ替えで自然に戻る）</summary>
    public bool Blocked { get; set; }

    /// <summary>小数の引き算の端数で、撃つのが1回遅れないための許し（フレーム）</summary>
```

### 3-b. 撃つかどうか
置き換え前:
```csharp
        bool wantsFire = automatic ? fire.Down : fire.Pressed;
```
置き換え後:
```csharp
        bool wantsFire = !Blocked && (automatic ? fire.Down : fire.Pressed);
```

## 手順 4. 回避のスクリプト
**新しいファイル** `Games/Sandbox/scripts/Dodge.cs`:

```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 回避。押すと、移動の入力の方（無ければ向いている方）へ決めたフレームだけ素早く動く。出始めは無敵。
/// </summary>
/// <remarks>
/// - 回避の間は歩き（CommandMove）と射撃（Shooter）を止める。向き（AimFacing）は変えられるが、動く向きは押したときのまま。
/// - 無敵は自分の Collider を切る（当たりが素通りする）。CharacterBody は自分の enabled を見ないので、床も壁も抜けない。
/// - CommandMove と Collider の enabled はこの部品が持つ（Start で必ず true に戻す）。
/// - シーンでは AimFacing の後・Shooter の前に並べる（向いてから出る・押した更新から撃たない）。
/// </remarks>
public sealed class Dodge : Behaviour
{
    public string dodgeAction = "Dodge";
    public string moveAction = "Move";
    /// <summary>1秒に進む距離</summary>
    public float speed = 22.0f;
    /// <summary>回避の長さ（フレーム）</summary>
    public float durationFrames = 18.0f;
    /// <summary>押してから無敵の長さ（フレーム）。0 なら無敵なし</summary>
    public float invincibleFrames = 12.0f;
    /// <summary>終わってから、次を出せるまで（フレーム）</summary>
    public float cooldownFrames = 24.0f;
    /// <summary>移動の入力がこれより短ければ「入力が無い」</summary>
    public float deadZone = 0.3f;
    /// <summary>出したときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string sound = "";

    /// <summary>小数の端数で1回遅れないための許し（フレーム）</summary>
    const float Epsilon = 1e-3f;

    /// <summary>回避を始めてからのフレーム。していなければ負</summary>
    float elapsed = -1.0f;
    float cooldown;
    Vector3 direction;
    bool invincible;

    public bool IsDodging => elapsed >= 0.0f;

    public override void Start()
    {
        if (Entity.Character is null) { Debug.LogError($"[Sandbox] Dodge: {Entity.Name} needs a CharacterBody"); }
        // 回避の途中でスクリプトが入れ替わると、保存される enabled だけが false のまま残る。必ず戻す
        SetWalking(true);
        SetCollider(true);
    }

    public override void Update()
    {
        if (IsDodging)
        {
            Advance();
            return;
        }
        if (cooldown > 0.0f) { cooldown -= Time.FrameDelta; }
        if (Input(dodgeAction).Pressed && cooldown <= Epsilon) { Begin(); }
    }

    void Begin()
    {
        Vector2 move = Input(moveAction).Axis;
        Vector3 wanted = move.LengthSquared() >= deadZone * deadZone ? CameraPlane.ToWorld(move) : Transform.Forward;
        wanted.Y = 0.0f;
        direction = Vector3.Normalize(wanted);
        // この更新は、もう CommandMove が歩きを頼んだ後。速さが足されないよう、動くのは次の更新から
        elapsed = 0.0f;

        SetWalking(false);
        if (Entity.GetComponent<Shooter>() is Shooter shooter) { shooter.Blocked = true; }
        if (invincibleFrames > 0.0f)
        {
            invincible = true;
            SetCollider(false);
        }
        if (sound.Length > 0) { Audio.Play(sound, Transform.Position); }
    }

    void Advance()
    {
        Entity.Character?.Move(direction * speed);
        elapsed += Time.FrameDelta;
        if (invincible && elapsed >= invincibleFrames - Epsilon) { EndInvincible(); }
        if (elapsed >= durationFrames - Epsilon) { End(); }
    }

    void End()
    {
        elapsed = -1.0f;
        cooldown = cooldownFrames;
        if (invincible) { EndInvincible(); }
        SetWalking(true);
        if (Entity.GetComponent<Shooter>() is Shooter shooter) { shooter.Blocked = false; }
    }

    void EndInvincible()
    {
        invincible = false;
        SetCollider(true);
    }

    void SetWalking(bool enabled) => SetEnabled("CommandMove", enabled);
    void SetCollider(bool enabled) => SetEnabled("Collider", enabled);

    void SetEnabled(string component, bool enabled)
    {
        Entity.SetComponentJson(component, enabled ? "{\"enabled\":true}" : "{\"enabled\":false}");
    }
}
```
- 打ち間違えやすい所: `Epsilon`・`invincible`・`elapsed`・`IsDodging`。C# は大文字と小文字を区別する。**写して貼るのが確実**。
- 保存したら、ログに `error CS` が無いこと・`loaded 0 C# system(s) and 22 C# component(s)` を見る（`Dodge` が1つ増える。`CameraPlane` は部品ではないので数に入らない）。

## 手順 5. `player` に付ける
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`** の `player`。**`AimFacing` と `Shooter` の間**に置く（部品の並び＝呼ばれる順）。

置き換え前:
```json
        "AimFacing": {},
        "Shooter": {
```
置き換え後:
```json
        "AimFacing": {},
        "Dodge": {
          "cooldownFrames": 24.0,
          "deadZone": 0.3,
          "dodgeAction": "Dodge",
          "durationFrames": 18.0,
          "invincibleFrames": 12.0,
          "moveAction": "Move",
          "sound": "jump",
          "speed": 22.0
        },
        "Shooter": {
```
- エディタを開いたまま手で書き換えたら、Ctrl+S の前に**読み直す**。
- エディタの「+ 部品を足す」で付けると最後（`Shooter` の後ろ）に並ぶ。その場合は JSON で前へ動かす（後ろのままだと、押した更新に1発出ることがある）。
- `sound` の `jump` は今ある音の間に合わせ。

## 手順 6. 自動テストの台本を足す
**新しいファイル** `Games/Sandbox/resources/tests/shooter_dodge.json`:

```json
{
  "description": "全方位シューティング ④ 回避: 移動の入力の方へ決めた距離・歩きと足されない・出始めだけ無敵・回避中は撃てず終わると撃つ・待ち時間・入力が無ければ狙う向き・壁を抜けない",
  "scene": "AL4_2_battle",
  "steps": [
    { "wait": 0.1 },

    { "log": "dodge up while walking up and holding Fire: 22 m/s * 18 frames = 6.6 m, plus one walking update (12.5 / 60 = 0.21 m)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -10, 0.5, -5 ] } } },
    { "do": "input.press", "args": { "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "wait": 0.1 },
    { "do": "input.press", "args": { "action": "Move", "axis": [ 0, 1 ], "seconds": 0.3167 } },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.5 } },
    { "do": "input.press", "args": { "action": "Dodge", "seconds": 0.0167 } },

    { "wait": 0.1 },
    { "log": "invincible at the start, no walking, no shots" },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Collider.enabled", "equals": false },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.CommandMove.enabled", "equals": false },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "wait": 0.15 },
    { "log": "15 updates: no longer invincible, but still dodging" },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Collider.enabled", "equals": true },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.CommandMove.enabled", "equals": false },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "error": "not found" },

    { "wait": 0.15 },
    { "log": "finished: the distance is exact, walking is back, held Fire shoots again" },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ -10, 0.5, 1.808 ], "tolerance": 0.03 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.CommandMove.enabled", "equals": true },
    { "expect": "entity.get", "args": { "name": "PlayerShot" } },

    { "log": "cooldown (24 frames): a press now does nothing" },
    { "do": "input.press", "args": { "action": "Dodge", "seconds": 0.0167 } },
    { "wait": 0.1 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ -10, 0.5, 1.808 ], "tolerance": 0.03 },

    { "log": "after the cooldown, without Move: dodge to the aimed direction (+X)" },
    { "wait": 0.4 },
    { "do": "input.press", "args": { "action": "Dodge", "seconds": 0.0167 } },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ -3.4, 0.5, 1.808 ], "tolerance": 0.03 },

    { "log": "into the right wall (its face is at x = 15.63): stops there even while the collider is off" },
    { "wait": 0.4 },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 13, 0.5, 0 ] } } },
    { "do": "input.press", "args": { "action": "Dodge", "seconds": 0.0167 } },
    { "wait": 0.15 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Collider.enabled", "equals": false },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.0", "near": 15.13, "tolerance": 0.05 },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.0", "near": 15.13, "tolerance": 0.05 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.1", "near": 0.5, "tolerance": 0.02 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "components.Collider.enabled", "equals": true },
    { "screenshot": "logs/tests/shooter_dodge.png" }
  ]
}
```
- 距離が `near` ±0.03 で合うことが、「歩きと足されていない」「18 回ちょうど動いた」の両方の確かめになる（1回ずれると 0.37 m 違う）。

---

## 軽い解説
- **`Pressed` を使う**ので、押しっぱなしでは1回しか出ない。待ち時間の間に押した分は覚えない（早押しを受け付ける「先行入力」は、手触りを見てから）。
- **`Start` と `Update`**: `Start` は最初の `Update` の前に1回。スクリプトが入れ替わった後にも呼ばれるので、後始末を忘れた状態を直す場所にしている。
- **回避中も狙える**: `AimFacing` は止めていないので、動きながら次の相手を狙える。動く向きは押したときに決めた `direction` のまま。
- **敵を作ったとき**: 敵の弾の `hits` に `player` を書けば、無敵の間は当たらずに素通りする。

## 気をつけること
- 無敵の間は `Collider` が無いのと同じなので、**拾い物も取れず、動く敵も押さずにすり抜ける**。無敵が終わった所で敵や弾に重なっていれば、そこで当たる。
- 回避中に `Collider` や `CommandMove` の `enabled` をほかのスクリプトで触らない（`Dodge` が戻す）。
- ヒットストップの間は `FrameDelta` が 0 なので、回避も無敵も進まない。

## 確かめ方
1. ビルドは要らない。ログに `error CS` が無いこと。
2. 自動テスト（`Games/Sandbox` で）: `..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests` が全部通る（`shooter_dodge` が増え、`shooter_aim`・`shooter_fire`・`shoot_coin` も通ったまま）。
3. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`（終了コード 0）。
4. 手で触る（ここはユーザー）: Space / LT で入れた方へ動く・離していれば狙う方へ・撃ちながら押すと撃つのが止まり、終わると続く・連打しても待ち時間がある・壁で止まる。**速さ・長さ・待ち時間の気持ちよさ**は Inspector の `Dodge` で変えながら（再生中に変えた値は停止で戻るので、よければ控えて JSON へ）。

## 手引き・文書の直し
- `docs/guide/05_scripts.md` の見本の一覧に「`AimFacing`（狙う向きを向く）・`Dodge`（回避。出始めは無敵）」を足す。`node project/tools/guide/build.mjs`。
- `docs/design/tests.md` の台本の一覧に `shooter_dodge` を1行。
- `docs/history.md` に1行: 「2026-11-xx: Sandbox の `Dodge`（回避。移動の入力の方へ・無ければ狙う向き・出始めだけ無敵・回避中は撃てない・待ち時間。ユーザーと決めた）。`Shooter.Blocked`・`CameraPlane`」。
