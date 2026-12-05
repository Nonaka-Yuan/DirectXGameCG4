# 全方位シューティング ⑨ 表（タイムライン）で壁を降らせる

場所: `Games/Sandbox`。**C++ は書かない。** 仕様は `docs/impl/shooter_plan_gimmick_walls.md`。
2026-12-02 に Claude がこの手順書を作った（コードはユーザーが書く）。同じ中身を、捨てる写しのゲームで書いて、台本（Debug・Development の 51 本）と起動テストが通るところまで確かめてある。

## 決めたこと（2026-12-02 にユーザーと決めた）
- 壁は**ランダムにせず、ゲームの時間で決めた表**に書いた順に降らせる。表は `resources/stages/<名前>.stage.json`。
- 影を **1 秒前**から出す（だんだん濃く）→ 上から **0.3 秒**で落ちる → 着地したら壁になる。
- 壁の大きさは **長さ 6・高さ 1・厚さ 0.5**。表の行で変えられる。
- 着地した所にプレイヤーや敵が居たら、**壁の厚みの向きで、今居る側へ**押し出す。
- 壁は着地から **20 秒**で消える（表の行で変えられる）。最後の 2 秒は点滅。
- 表が最後まで進み、**敵を全部倒したらクリア**（「CLEAR」と出すだけ）。
- `AL4_2_battle` には試しに **3 枚（5・10・15 秒）**。
- 今回は**ふつうの壁だけ**。分ける壁（⑩）・貫通の壁（⑪）は後で。

### これからのゲームの形（2026-12-02 にユーザーから）
左から大きいボスが追ってきて攻撃もしてくる。右からは雑魚が出てくる。プレイヤーは右へ進み続け、降ってくる壁を使いながら戦い、**ボスを倒したらクリア**。
今回の作りで、この形に向けて気をつけたこと:
- 表の場所は**世界の座標**で書く。場が右へ長くなっても、表の場所を右へ書き足していくだけでよい。
- 表には今は `walls` だけを書くが、後で敵も同じファイル（`enemies`）に書けるように、知らないキーは問題として報告するだけにしてある（足すときに `StageTimeline` の読める名前を増やす）。
- クリアの判定は `StageTimeline.Update` の最後の数行だけにまとめた。ボスを倒したらクリア、に変えるときはそこを直す。

---

## 何を・なぜ（設計の要点）

### 1. 2つの部品に分ける
```
StageTimeline（シーンに1つ）── 時刻が来たら ──▶ World.Instantiate("FallingWall", 場所, 向き)
                                                     │
                                       FallingWall（壁1枚が自分で: 影 → 落ちる → 着地 → 点滅 → 消える）
```
- **表は「いつ・何を・どこに」だけ**を知っている。壁がどう降るかは知らない。
- **壁は自分の一生だけ**を知っている。表から出たか、台本の `prefab.spawn` で出たかを知らない（だから台本で壁1枚だけを試せる）。
- 出す物はプレハブの名前なので、⑩・⑪の壁は、プレハブを足して表に名前を書くだけで出せる。

### 2. 壁のプレハブは「根・見た目・影」の3つ
```
FallingWall（根。当たり。着地まで enabled: false。動かない）
├─ Body（見た目の箱。落ちる間だけ上にある。見せないときは大きさ 0）
└─ Shadow（床に置いた薄い板。黒の半透明。濃さを変える）
```
- **当たりと位置の根拠は根。** 落ちる見た目は子の `Body` を動かすだけ。落ちている間は当たりを切っておくので、弾は通り抜ける。
- `MeshRenderer` に「見せない」の欄が無いので、見せないときは**大きさを 0** にする（⑥と同じ考え）。
- 大きさは `FallingWall` の `size` 1か所にだけ書き、`Body`・`Shadow`・`Collider` の大きさは、そこから作る。表で `size` を変えれば全部が合う。

### 3. 着地の押し出し
着地した瞬間に、プレイヤー（`CharacterBody`）と敵（`Enemy`）を調べて、壁の中（壁の長さ・厚さに `pushRadius` 0.75 を足した範囲）に居たら、厚みの向きで今居る側へ動かす。
- 確かめたこと: 厚さ 0.5 の壁なら、プレイヤーはまん中に重なっても、エンジン（`CharacterBody`）が横へ押し出して**床は抜けなかった**。それでも C# で押し出すのは、
  - **動かない敵は、エンジンが押し出さない**（動かない物どうし）。
  - 押し出す向きを「今居る側」に決められる（エンジン任せだと向きを選べない）。
  - 壁を厚くしたとき（⑥のように）下へ押されることがある。
- 押し出すのは着地の1回だけ。その後に歩いて当たるのは、ふつうの壁と同じ。

### 4. 表を読む
- `File.ReadAllText("resources/stages/…")`。ゲームを開くと、今いる場所（カレントディレクトリ）がゲームのフォルダになるので、`resources/…` で読める（`MoveRunner` と同じ）。
- **`JsonNode` で読む。** 自分のクラスへ `JsonSerializer` で読むと、スクリプトの入れ替えで古いコードを捨てられなくなる（`Scripting/CLAUDE.md`）。
- **知らないキーは問題として報告する。** `atSecond` のような打ち間違いが、黙って無視されないように（決まり「値を縛る確認を添える」）。
- 行は**時刻の順に並べ直す**（同じ時刻なら書いた順）。表を書く人が順番を気にしなくてよい。

### 5. 時間と入れ替え
- 時間は `Time.DeltaTime` を足していく（ゲームの時間。スロー・ヒットストップで遅れる。決まり「毎秒の値 × DeltaTime」）。
- 経った秒は `[SerializeField]` で保存する。**再生中に C# を保存して入れ替えても、表は続きから**進み、出した壁が二重に出ない（壁の `age`・`landed` も同じ）。

---

## 手順 1. 降ってくる壁のスクリプト
**新しいファイル** `Games/Sandbox/scripts/FallingWall.cs`:
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 降ってくる壁。出てから warnSeconds の間は床に影だけを出し、fallSeconds で上から落ちて着地したら壁になる。
/// 着地から lifeSeconds で消える（最後の blinkSeconds は点滅）。
/// </summary>
/// <remarks>
/// プレハブの形: 根（Collider。着地まで enabled は false）・子の Body（見た目の箱）・子の Shadow（床の影の板）。
/// 大きさは size だけに書く（Body・Shadow・Collider の大きさは、ここから毎回作る）。表（StageTimeline）から行ごとに変えられる。
/// 見た目は Body・Shadow を動かすだけで、根は動かさない（当たりと位置の根拠は根）。
/// </remarks>
public sealed class FallingWall : Behaviour
{
    /// <summary>壁の大きさ（m）。x が長さ・y が高さ・z が厚さ</summary>
    public Vector3 size = new(6.0f, 1.0f, 0.5f);
    /// <summary>影を出してから落ち始めるまで（秒）</summary>
    public float warnSeconds = 1.0f;
    /// <summary>落ちるのにかかる秒</summary>
    public float fallSeconds = 0.3f;
    /// <summary>落ち始める高さ（着地した所から上へ m）</summary>
    public float fallHeight = 8.0f;
    /// <summary>着地してから消えるまで（秒）</summary>
    public float lifeSeconds = 20.0f;
    /// <summary>消える前に点滅する秒</summary>
    public float blinkSeconds = 2.0f;
    /// <summary>点滅で、見える・見えないを切り替える間隔（秒）</summary>
    public float blinkIntervalSeconds = 0.1f;
    /// <summary>落ちる直前の影の濃さ（0〜1）。出た瞬間は 0 から、だんだん濃く</summary>
    public float shadowAlpha = 0.5f;
    /// <summary>着地したとき、この距離（m・壁の面から）に体の中心がある物を、壁の外へ押し出す（プレイヤーの箱の角まで 0.71）</summary>
    public float pushRadius = 0.75f;
    /// <summary>着地で少しだけカメラを揺らす強さ（0 なら揺らさない）</summary>
    public float landShake = 0.15f;
    public string bodyName = "Body";
    public string shadowName = "Shadow";

    /// <summary>出てからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float age;
    /// <summary>着地したか（入れ替えでも、もう一度押し出さない。保存する）</summary>
    [SerializeField] bool landed;
    /// <summary>今の影の濃さ（-1 はまだ書いていない）</summary>
    float shownAlpha = -1.0f;

    public override void Update()
    {
        age += Time.DeltaTime;
        float landAt = warnSeconds + fallSeconds;
        Entity? body = Entity.FindChild(bodyName);
        Entity? shadow = Entity.FindChild(shadowName);

        if (age < warnSeconds)
        {
            // 影だけ。だんだん濃く
            SetBody(body, visible: false, height: fallHeight);
            SetShadow(shadow, shadowAlpha * age / warnSeconds);
            return;
        }
        if (age < landAt)
        {
            // 落ちる（だんだん速く）
            float p = (age - warnSeconds) / fallSeconds;
            SetBody(body, visible: true, height: fallHeight * (1.0f - p * p));
            SetShadow(shadow, shadowAlpha);
            return;
        }
        if (!landed)
        {
            landed = true;
            Land();
        }

        float left = landAt + lifeSeconds - age;
        if (left <= 0.0f)
        {
            Entity.Destroy();
            return;
        }
        // 最後の blinkSeconds は点滅（見た目だけ。当たりは消えるまで残る）
        bool visible = left > blinkSeconds || (int)(left / blinkIntervalSeconds) % 2 == 0;
        SetBody(body, visible, height: 0.0f);
        SetShadow(shadow, 0.0f);
    }

    /// <summary>当たりを入れて、重なっている物を押し出す</summary>
    void Land()
    {
        string collider = FormattableString.Invariant(
            $"{{\"enabled\":true,\"size\":[{size.X},{size.Y},{size.Z}],\"center\":[0,{size.Y * 0.5f},0]}}");
        Entity.SetComponentJson("Collider", collider);
        foreach (Entity e in World.Query("CharacterBody")) { PushOut(e); }
        foreach (Entity e in World.Query("Enemy")) { PushOut(e); }
        if (landShake > 0.0f) { Camera.Shake(landShake, 0.15f); }
    }

    /// <summary>
    /// 壁の厚みの向き（ローカルの z）で、今居る側へ押し出す。重なっていない物は動かさない。
    /// 先に動かすのは、solid で動かない壁と重なった CharacterBody が、下へ押されて床を抜けるため（⑥で見つけた）
    /// </summary>
    void PushOut(Entity e)
    {
        Transform wall = Transform;
        Transform t = e.Transform;
        Vector3 local = Rotations.Rotate(Quaternion.Conjugate(wall.Rotation), t.Position - wall.Position);
        float halfLength = size.X * 0.5f + pushRadius;
        float halfThick = size.Z * 0.5f + pushRadius;
        if (MathF.Abs(local.X) >= halfLength || MathF.Abs(local.Z) >= halfThick) { return; }

        local.Z = local.Z >= 0.0f ? halfThick : -halfThick;
        Vector3 pushed = wall.Position + Rotations.Rotate(wall.Rotation, local);
        t.Position = new Vector3(pushed.X, t.Position.Y, pushed.Z);
        e.Transform = t;
        Debug.Log($"[Sandbox] FallingWall: pushed {e.Name} out of {Entity.Name}");
    }

    /// <summary>Body を、着地した所から height だけ上に置く。見せないときは大きさ 0</summary>
    void SetBody(Entity? body, bool visible, float height)
    {
        if (body is not Entity b) { return; }
        Transform t = b.Transform;
        t.Position = new Vector3(0.0f, size.Y * 0.5f + height, 0.0f);
        t.Scale = visible ? size : Vector3.Zero;
        b.Transform = t;
    }

    /// <summary>影の濃さ。0 なら見せない（大きさ 0）</summary>
    void SetShadow(Entity? shadow, float alpha)
    {
        // 色は JSON で書き換えるので、変わったときだけ
        if (shadow is not Entity s || alpha == shownAlpha) { return; }
        shownAlpha = alpha;
        Transform t = s.Transform;
        t.Position = new Vector3(0.0f, 0.01f, 0.0f);
        t.Scale = alpha > 0.0f ? new Vector3(size.X, 0.02f, size.Z) : Vector3.Zero;
        s.Transform = t;
        s.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[0,0,0,{alpha}]}}"));
    }
}
```

## 手順 2. 表のスクリプト
**新しいファイル** `Games/Sandbox/scripts/StageTimeline.cs`:
```csharp
using System.Numerics;
using System.Text.Json;
using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ステージの表（resources/stages/名前.stage.json）を読み、ゲームの時間で決めた時刻に、決めた物を決めた場所へ出す。
/// 表が最後まで進み、敵（Enemy）が全部いなくなったらクリア。シーンに1つ置く。
/// </summary>
/// <remarks>
/// ランダムは使わない（毎回同じ。覚えて上手くなれる）。時間はゲームの時間（スロー・ヒットストップで遅れる）。
/// 表は始まったときに1回だけ読む。書き換えたら再生し直す。
/// </remarks>
public sealed class StageTimeline : Behaviour
{
    /// <summary>表の名前（resources/stages/ の stage.json の前）</summary>
    public string stage = "";
    /// <summary>クリアで出す UI（名前）。空なら出さない</summary>
    public string clearLabel = "UIClear";

    /// <summary>始まってからの秒（入れ替えでも続きから。保存する）</summary>
    [SerializeField] float elapsed;
    /// <summary>クリアしたか（保存する）</summary>
    [SerializeField] bool cleared;

    sealed class WallEntry
    {
        public float AtSeconds;
        public required string Prefab;
        public Vector3 Position;
        public float YawDegrees;
        /// <summary>行に書いてあれば、プレハブの FallingWall の値を上書きする（書いていなければ null）</summary>
        public float? LifeSeconds;
        public Vector3? Size;
    }

    readonly List<WallEntry> walls = new();
    /// <summary>次に出す行</summary>
    int next;

    public override void Start()
    {
        walls.Clear();
        Load();
        // 入れ替えで呼ばれたときは、もう出した行を飛ばす（elapsed は保存してある）
        next = elapsed > 0.0f ? walls.Count(w => w.AtSeconds <= elapsed) : 0;
    }

    public override void Update()
    {
        elapsed += Time.DeltaTime;
        while (next < walls.Count && walls[next].AtSeconds <= elapsed)
        {
            Spawn(walls[next]);
            ++next;
        }

        if (cleared || next < walls.Count) { return; }
        if (World.Query("Enemy").Any()) { return; }
        cleared = true;
        Debug.Log($"[Sandbox] StageTimeline: {stage} cleared at {elapsed:F2} s");
        if (clearLabel.Length == 0) { return; }
        if (World.Find(clearLabel) is Entity label) { label.ShowUI(); }
        else { Debug.LogError($"[Sandbox] StageTimeline: clear label \"{clearLabel}\" was not found"); }
    }

    void Spawn(WallEntry w)
    {
        Quaternion rotation = Rotations.AxisAngle(Vector3.UnitY, w.YawDegrees * (MathF.PI / 180.0f));
        if (World.Instantiate(w.Prefab, w.Position, rotation) is not Entity entity)
        {
            Debug.LogError($"[Sandbox] StageTimeline: prefab \"{w.Prefab}\" was not found ({stage} at {w.AtSeconds} s)");
            return;
        }
        // 行ごとの上書き（書いたキーだけ）
        var values = new JsonObject();
        if (w.LifeSeconds is float life) { values["lifeSeconds"] = life; }
        if (w.Size is Vector3 size) { values["size"] = new JsonArray(size.X, size.Y, size.Z); }
        if (values.Count > 0) { entity.SetComponentJson("FallingWall", values.ToJsonString()); }
    }

    // ---- 表を読む（JsonNode で読む。自分のクラスへ JsonSerializer で読まない: 入れ替えで古いコードを捨てられなくなる） ----

    static readonly string[] kTopKeys = [ "walls" ];
    static readonly string[] kWallKeys = [ "atSeconds", "prefab", "position", "yawDegrees", "lifeSeconds", "size" ];

    void Load()
    {
        string path = $"resources/stages/{stage}.stage.json";
        if (stage.Length == 0 || !File.Exists(path))
        {
            Debug.LogError($"[Sandbox] StageTimeline: {path} was not found");
            return;
        }
        try
        {
            if (JsonNode.Parse(File.ReadAllText(path)) is not JsonObject root) { throw new FormatException("the top must be an object"); }
            CheckKeys(root, kTopKeys, path);
            if (root["walls"] is JsonArray list)
            {
                for (int i = 0; i < list.Count; ++i)
                {
                    if (list[i] is not JsonObject row) { throw new FormatException($"walls[{i}] must be an object"); }
                    CheckKeys(row, kWallKeys, $"{path} walls[{i}]");
                    walls.Add(new WallEntry
                    {
                        AtSeconds = Required(row, "atSeconds", i).GetValue<float>(),
                        Prefab = Required(row, "prefab", i).GetValue<string>(),
                        Position = ReadVector3(Required(row, "position", i)),
                        YawDegrees = row["yawDegrees"]?.GetValue<float>() ?? 0.0f,
                        LifeSeconds = row["lifeSeconds"]?.GetValue<float>(),
                        Size = row["size"] is JsonNode s ? ReadVector3(s) : null,
                    });
                }
            }
            // 時刻の順に並べる（同じ時刻なら書いた順。List.Sort は同じ値の順を保たないので OrderBy）
            List<WallEntry> sorted = walls.OrderBy(w => w.AtSeconds).ToList();
            walls.Clear();
            walls.AddRange(sorted);
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or FormatException)
        {
            walls.Clear();
            Debug.LogError($"[Sandbox] StageTimeline: {path}: {ex.Message}");
        }
    }

    /// <summary>知らないキーは問題として報告する（打ち間違いが黙って既定値にならないように）</summary>
    static void CheckKeys(JsonObject obj, string[] known, string where)
    {
        foreach (var (key, _) in obj)
        {
            if (!known.Contains(key)) { Debug.LogError($"[Sandbox] StageTimeline: {where}: unknown key \"{key}\""); }
        }
    }

    static JsonNode Required(JsonObject row, string key, int index) =>
        row[key] ?? throw new FormatException($"walls[{index}] needs \"{key}\"");

    static Vector3 ReadVector3(JsonNode node)
    {
        if (node is not JsonArray a || a.Count != 3) { throw new FormatException($"{node.ToJsonString()} must be [x, y, z]"); }
        return new Vector3(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>());
    }
}
```

> 保存したら、ログに `error CS` が無いこと・`loaded 0 C# system(s) and 28 C# component(s)`（2つ増える）を見る。

## 手順 3. 壁のプレハブ
**新しいファイル** `Games/Sandbox/resources/prefabs/FallingWall.json`:
```json
{
  "entities": [
    {
      "name": "FallingWall",
      "components": {
        "Transform": {
          "position": [ 0.0, 0.0, 0.0 ]
        },
        "Collider": {
          "shape": "obb",
          "size": [ 6.0, 1.0, 0.5 ],
          "center": [ 0.0, 0.5, 0.0 ],
          "layer": "wall",
          "hits": [ "*", "player" ],
          "solid": true,
          "movable": false,
          "enabled": false
        },
        "FallingWall": {
          "size": [ 6.0, 1.0, 0.5 ],
          "warnSeconds": 1.0,
          "fallSeconds": 0.3,
          "lifeSeconds": 20.0
        }
      }
    },
    {
      "name": "Body",
      "components": {
        "Transform": {
          "parent": "FallingWall",
          "scale": [ 0.0, 0.0, 0.0 ]
        },
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 0.244637, 0.413558, 0.637131, 1.0 ],
          "shading": "toon"
        }
      }
    },
    {
      "name": "Shadow",
      "components": {
        "Transform": {
          "parent": "FallingWall",
          "scale": [ 0.0, 0.0, 0.0 ]
        },
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 0.0, 0.0, 0.0, 0.0 ],
          "blend": "normal",
          "shading": "unlit"
        }
      }
    }
  ]
}
```
- 色は今の壁（`wall` プレハブ）と同じ青。
- 根の `Collider` は `obb`（回した壁でも、回した形で当たる。今の `wall` は `aabb`）。

## 手順 4. 表
**新しいファイル** `Games/Sandbox/resources/stages/AL4_2_battle.stage.json`（フォルダ `stages` も作る）:
```json
{
  "walls": [
    { "atSeconds": 5.0,  "prefab": "FallingWall", "position": [ -6.0, 0.0, 4.0 ],  "yawDegrees": 0 },
    { "atSeconds": 10.0, "prefab": "FallingWall", "position": [ 1.5, 0.0, -6.0 ],  "yawDegrees": 90 },
    { "atSeconds": 15.0, "prefab": "FallingWall", "position": [ -8.0, 0.0, -5.0 ], "yawDegrees": 45 }
  ]
}
```
| キー | 要る？ | 中身 |
|---|---|---|
| `atSeconds` | 要る | 始まってから何秒で出すか（影が出る時刻。着地はその 1.3 秒後） |
| `prefab` | 要る | 出すプレハブの名前 |
| `position` | 要る | 場所 `[x, y, z]`（y は床の高さ。ふつう 0） |
| `yawDegrees` | | 向き（度）。0 なら長さが左右（x）。90 なら奥行き（z） |
| `lifeSeconds` | | 着地から消えるまで（書かなければプレハブの 20） |
| `size` | | 大きさ `[長さ, 高さ, 厚さ]`（書かなければプレハブの 6, 1, 0.5） |

## 手順 5. シーンに置く
**`Games/Sandbox/resources/scenes/AL4_2_battle.json`**（エディタで開いたまま手で書き換えたら、Ctrl+S の前に読み直す。エディタで足すなら、空のエンティティに `StageTimeline` を、UI の文字を1つ作って名前を `UIClear` に）。
`entities` の最後の物の後ろに、2つ足す（前の物の `}` の後ろに `,` を付ける）:
```json
    {
      "name": "StageTimeline",
      "components": {
        "StageTimeline": {
          "stage": "AL4_2_battle",
          "clearLabel": "UIClear"
        }
      }
    },
    {
      "name": "UIClear",
      "components": {
        "UIRect": {
          "anchorMax": [ 0.5, 0.5 ],
          "anchorMin": [ 0.5, 0.5 ],
          "pivot": [ 0.5, 0.5 ],
          "position": [ 0.0, 0.0 ],
          "size": [ 800.0, 200.0 ],
          "visible": false
        },
        "Label": {
          "align": "center",
          "color": [ 1.0, 0.9, 0.3, 1.0 ],
          "font": "engine:NotoSansJP",
          "fontSize": 140.0,
          "shadow": [ 4.0, 4.0 ],
          "shadowColor": [ 0.0, 0.0, 0.0, 0.8 ],
          "text": "CLEAR",
          "verticalAlign": "middle",
          "weight": 700
        }
      }
    }
```
- `UIClear` は `visible: false`（クリアしたら `StageTimeline` が `ShowUI()` で出す）。
- 今の敵は1秒で復活する（試し用）ので、`AL4_2_battle` ではまだクリアにならない。

## 手順 6. 台本
### 6-a. 台本用の表
**新しいファイル** `Games/Sandbox/resources/stages/test_walls.stage.json`。わざと時刻の逆の順に書いてある（並べ直すことを確かめるため）:
```json
{
  "walls": [
    { "atSeconds": 1.0, "prefab": "FallingWall", "position": [ 4.0, 0.0, -4.0 ], "yawDegrees": 90, "lifeSeconds": 2.0 },
    { "atSeconds": 0.5, "prefab": "FallingWall", "position": [ -8.0, 0.0, 6.0 ], "size": [ 3.0, 1.0, 0.5 ] }
  ]
}
```

### 6-b. 壁1枚
**新しいファイル** `Games/Sandbox/resources/tests/shooter_falling_wall.json`:
```json
{
  "description": "全方位シューティング ⑨ 降ってくる壁: 1秒は影だけ（だんだん濃く・弾は通り抜ける）・0.3秒で落ちる・着地したら弾が跳ねる・重なったプレイヤーと敵を厚みの向きへ押し出す（床を抜けない）・寿命で消える",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 12, 0.5, 9 ] } } },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ -2, 0.5, -4 ] } } },
    { "do": "input.press", "args": { "name": "player", "action": "Aim", "axis": [ 1, 0 ], "seconds": 0.05 } },
    { "do": "prefab.spawn", "args": { "prefab": "FallingWall", "position": [ 4, 0, -4 ], "rotation": [ 0, 90, 0 ] } },

    { "log": "0.5 s: only the shadow, half as dark; no body, no collider, so a shot flies through" },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "Shadow" }, "at": "components.MeshRenderer.color.3", "near": 0.25, "tolerance": 0.03 },
    { "expect": "entity.get", "args": { "name": "Body" }, "at": "components.Transform.scale", "near": [ 0, 0, 0 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.Collider.enabled", "equals": false },
    { "do": "input.press", "args": { "name": "player", "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "greater": 5 },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },

    { "log": "1.1 s: falling (above the ground, full size)" },
    { "wait": 0.3 },
    { "expect": "entity.get", "args": { "name": "Body" }, "at": "components.Transform.position.1", "greater": 1.0 },
    { "expect": "entity.get", "args": { "name": "Body" }, "at": "components.Transform.scale", "near": [ 6, 1, 0.5 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.Collider.enabled", "equals": false },

    { "log": "1.5 s: landed; it is a wall now and a shot bounces off it" },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "Body" }, "at": "components.Transform.position", "near": [ 0, 0.5, 0 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.Collider.enabled", "equals": true },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.Collider.size", "near": [ 6, 1, 0.5 ], "tolerance": 0.001 },
    { "do": "input.press", "args": { "name": "player", "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.25 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.Transform.rotation.1", "near": -90, "tolerance": 0.5 },
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "worldPosition.0", "less": 3.8 },
    { "screenshot": "logs/tests/shooter_falling_wall.png" },
    { "do": "entity.destroy", "args": { "name": "PlayerShot" } },
    { "do": "entity.destroy", "args": { "name": "FallingWall" } },
    { "wait": 0.05 },

    { "log": "landing on the player and an enemy: pushed out along the thickness, to the side they were on (1 m from the middle of the wall: player -> z 4.2, enemy -> z 6.2)" },
    { "do": "entity.set", "args": { "name": "player", "component": "Transform", "value": { "position": [ 0, 0.5, 5 ] } } },
    { "do": "entity.set", "args": { "name": "Enemy", "component": "Transform", "value": { "position": [ 2, 0.5, 5.5 ] } } },
    { "do": "prefab.spawn", "args": { "prefab": "FallingWall", "position": [ 0, 0, 5.2 ] } },
    { "do": "entity.set", "args": { "name": "FallingWall", "component": "FallingWall", "value": { "lifeSeconds": 2.0 } } },
    { "wait": 1.5 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ 0, 0.5, 4.2 ], "tolerance": 0.05 },
    { "expect": "entity.get", "args": { "name": "Enemy" }, "at": "worldPosition", "near": [ 2, 0.5, 6.2 ], "tolerance": 0.001 },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition", "near": [ 0, 0.5, 4.2 ], "tolerance": 0.05 },

    { "log": "lifeSeconds 2 (it landed at 1.3 s): still there at 2.5 s, gone at 3.3 s" },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "FallingWall" } },
    { "wait": 0.9 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "Body" }, "error": "not found" }
  ]
}
```
- 壁は `prefab.spawn` で出す（表を通さずに、壁1枚の一生だけを見る）。
- 押し出しの距離は、壁のまん中から 厚さの半分 0.25 + `pushRadius` 0.75 = **1.0 m**。

### 6-c. 表
**新しいファイル** `Games/Sandbox/resources/tests/shooter_stage_timeline.json`:
```json
{
  "description": "全方位シューティング ⑨ ステージの表: 書いた順でなく時刻の順に出す・行の size と lifeSeconds で上書き・向きは yawDegrees・表が終わって敵が居なくなったらクリア",
  "scene": "shooter_test",
  "steps": [
    { "wait": 0.1 },
    { "do": "entity.create", "args": { "name": "Stage", "components": { "StageTimeline": { "stage": "test_walls", "clearLabel": "" } } } },

    { "log": "the enemy is gone early, but the table is not over yet: not cleared" },
    { "do": "entity.destroy", "args": { "name": "Enemy" } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "Stage" }, "at": "components.StageTimeline.cleared", "equals": false },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "error": "not found" },

    { "log": "0.5 s row (written second) comes first, with its own size" },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "worldPosition", "near": [ -8, 0, 6 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.FallingWall.size", "near": [ 3, 1, 0.5 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall" }, "at": "components.FallingWall.lifeSeconds", "near": 20, "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Stage" }, "at": "components.StageTimeline.cleared", "equals": false },

    { "log": "1.0 s row: turned 90 degrees, lifeSeconds 2; the table is over and no enemy is left: cleared" },
    { "wait": 0.5 },
    { "expect": "entity.get", "args": { "name": "FallingWall#2" }, "at": "worldPosition", "near": [ 4, 0, -4 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "FallingWall#2" }, "at": "components.Transform.rotation.1", "near": 90, "tolerance": 0.01 },
    { "expect": "entity.get", "args": { "name": "FallingWall#2" }, "at": "components.FallingWall.lifeSeconds", "near": 2, "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Stage" }, "at": "components.StageTimeline.cleared", "equals": true },

    { "log": "it lands at 2.3 s and is gone at 4.3 s" },
    { "wait": 2.4 },
    { "expect": "entity.get", "args": { "name": "FallingWall#2" } },
    { "wait": 0.9 },
    { "expect": "entity.get", "args": { "name": "FallingWall#2" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "FallingWall" } }
  ]
}
```
- `StageTimeline` は `entity.create` で台本の中で作る（`shooter_test` シーンには置かない。ほかの台本の最中に壁が降らないように）。
- クリアの文字は `shooter_test` に無いので `clearLabel: ""`。クリアしたかは保存される `cleared` を見る。
- 敵は `entity.destroy` で消す（`TakeDamage` を通らないので復活しない）。

---

## 軽い解説
- **`Rotations.Rotate(Quaternion.Conjugate(q), v)`**: 回転 `q` の逆向きに回す（世界の向き → 壁から見た向き）。押し出しは「壁から見た z（厚み）」を直してから、世界へ戻している。
- **`p * p`**: 落ちる割合 `p`（0→1）を2乗すると、はじめゆっくり・だんだん速く（重力っぽく）なる。
- **`(int)(left / blinkIntervalSeconds) % 2 == 0`**: 残り秒を 0.1 秒ごとに区切って、偶数番だけ見せる（点滅）。
- **`List.Sort` を使わず `OrderBy`**: `List.Sort` は同じ値の順番を保たない。`OrderBy` は保つ（同じ時刻の行が書いた順に出る）。
- **`values.ToJsonString()`**: 行に書いたキーだけを `FallingWall` に書く。書いていないキーはプレハブの値のまま。

## 気をつけること
- **表は始まったときに1回だけ読む。** 表を書き換えたら、再生し直す。
- 時刻は**影が出る時刻**。着地はその 1.3 秒後（`warnSeconds` 1 + `fallSeconds` 0.3）。
- 壁は `wall` の層なので、弾は跳ねる。カメラの壁よけ（`CameraFollow` の `avoidWalls`）の相手にもなりうる。カメラの前に高い壁を置くと、カメラが寄るかもしれない。
- `EnemyRespawner` は、復活する場所に壁があっても待たない（歩く物だけを見る）。敵の居た所に壁を降らせると、壁の中に復活する。
- 押し出した先に別の壁があると、そこからはエンジンが押し出す。
- 今の `AL4_2_battle` では、`ShieldEnemy#2` がプレイヤーの始まりの場所のすぐ前（z 2.26）に居て、盾がプレイヤーに触れている。

## 確かめ方
1. ログに `error CS` と `[Problem]` が無いこと。
2. `Games/Sandbox` で自動テスト（Debug と Development）:
```powershell
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
```
   終了コード 0。`shooter_falling_wall`・`shooter_stage_timeline` が通ること。
3. 起動テスト（`-scene AL4_2_battle -smoke -frames 120 -screenshot logs/smoke.png`。終了コード 0）。
   3枚とも降りた絵を見たいときは `-frames 1020`（17 秒）。
4. 手で触る: 5 秒で左上、10 秒でまん中の下、15 秒で左下に影が出て、壁が落ちてくる。着地した壁で弾が跳ねる。影の上に立っていると、着地で押し出される。

## 文書の直し
- `docs/design/tests.md` の台本の一覧に2行:
  - `shooter_falling_wall`: 「全方位シューティング: 降ってくる壁は1秒は影だけ（弾は通り抜ける）・0.3秒で落ちる・着地したら弾が跳ねる・重なったプレイヤーと敵を厚みの向きへ押し出す・寿命で消える」
  - `shooter_stage_timeline`: 「全方位シューティング: ステージの表は時刻の順に出す・行の size と lifeSeconds で上書き・向きは yawDegrees・表が終わって敵が居なくなったらクリア」
- `docs/guide/05_scripts.md` の見本の一覧に `FallingWall`（影 → 落ちる → 着地で壁になる → 寿命で消える）・`StageTimeline`（ステージの表から、決めた時刻に物を出す・クリア）。章の頭の日付も。`node project/tools/guide/build.mjs`。
- `docs/history.md` に1行: 「2026-12-02: ステージの表で壁を降らせる（Sandbox の `StageTimeline`・`FallingWall`・`resources/stages/*.stage.json`。影 1 秒・落下 0.3 秒・着地で押し出す・20 秒で消える・表が終わって敵が居なければクリア。ユーザーと決めた。`docs/impl/shooter_9_falling_walls.md`）」。
