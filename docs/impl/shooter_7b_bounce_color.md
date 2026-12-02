# 全方位シューティング ⑦b 弾を球にして、跳ねるごとに色をガラッと変える

場所: `Games/Sandbox` の弾（`Shot.cs` と `PlayerShot.json`）。**C++ は書かない。** ⑦（`docs/impl/shooter_7_bounce_power.md`）の続き。
2026-12-02 に Claude がこの手順書を作った（コードはユーザーが書く）。同じ中身を、捨てる写しのゲームで書いて、台本（Debug・Development の 48 本）と起動テストが通るところまで確かめてある。

## 決めたこと（2026-12-02 にユーザーと決めた）
- 弾の見た目を箱から**球**にする（本体も光も）。
- 色は少しずつ混ぜずに、**跳ねた瞬間に決めた色へ一気に切り替える**。
- 変えるのは**本体と光の両方**。

| 跳ねた回数 | 強さ | 色 | 本体の色 | 光の色（同じ色・濃さ `glowAlpha`） |
|---|---|---|---|---|
| 0 | 1 | 橙 | `[1, 0.6, 0.15, 1]`（プレハブの色） | `[1, 0.7, 0.2, 0.5]`（プレハブの色） |
| 1 | 2 | 水色 | `bounceColor1` `[0.3, 0.85, 1, 1]` | `[0.3, 0.85, 1, 0.6]` |
| 2 | 3 | 黄緑 | `bounceColor2` `[0.55, 1, 0.2, 1]` | `[0.55, 1, 0.2, 0.6]` |
| 3 | 4 | 赤紫 | `bounceColor3` `[1, 0.2, 0.75, 1]` | `[1, 0.2, 0.75, 0.6]` |

光の大きさは今までどおり、跳ねるごとに少しずつ大きくなる（跳ね切ると2倍）。

---

## 何を・なぜ（設計の要点）

### 1. 混ぜずに切り替える
⑦は「元の色から `poweredGlowColor` へ、跳ねた割合だけ近づける」（`Vector4.Lerp`）だった。これだと途中の色が似ていて、**何回跳ねたか見分けにくい**。
今回は回数ごとに色を決めて、`switch` で選ぶだけにする。色相（色味）が大きく離れた4色にしてあるので、遠くからでも回数が分かる。

### 2. 色はデータに書く（配列ではなく欄を3つ）
C# の部品で保存できる型は、数・文字・`Vector2〜4`・列挙だけで、**配列は保存できない**（`Behaviour.cs` の `FieldCodec`）。そこで `bounceColor1`〜`3` の3つの欄にする。Inspector やプレハブの JSON から色を変えられる。
- 跳ねる前の色は、プレハブの `MeshRenderer` の色をそのまま使う（`Shot` には書かない）。
- `bounces` を 4 以上にしたら、4回目からは `bounceColor3` のまま。

### 3. 光は本体と同じ色を、濃さだけ変えて
光（`Glow`）は `blend: add`（重ねて明るくする）なので、色の4つ目（濃さ）で強さが決まる。本体と同じ色に `glowAlpha` を入れて書く。`color with { W = glowAlpha }` は「`color` を写して、`W` だけ替えた値」。
⑦で作った「光の元の色を読んで覚える」（`ReadColor`）は要らなくなるので消す。大きさだけは今までどおり覚える。

### 4. 本体は光を受けない描き方（`unlit`）に
既定の描き方（`pbr`）は、光の向きで色が暗くなる。小さい弾だと、決めた色がくすんで見える。`MeshRenderer` の `shading` を **`unlit`**（色そのまま）にする。

### 5. 球にしても当たりは変わらない
当たりは前から球（`Collider` の `shape: sphere`・`radius` 0.6 × `scale` 0.25 = 0.15 m）。変えるのは見た目（`model`）だけなので、跳ね返りの計算（`bounceRadius` 0.15）もそのまま。

---

## 手順 1. `Shot.cs` の欄
**`Games/Sandbox/scripts/Shot.cs`**

置き換え前（`poweredGlowColor` の2行）:
```csharp
    /// <summary>跳ね切ったときの光（子の glowName）の色。跳ねるごとに、元の色からこの色へ近づく</summary>
    public Vector4 poweredGlowColor = new(1.0f, 0.15f, 0.55f, 0.9f);
```
置き換え後:
```csharp
    /// <summary>1回・2回・3回跳ねたときの色（本体。光は同じ色を glowAlpha の濃さで）。跳ねた瞬間に切り替わる。それより多く跳ねたら 3 の色</summary>
    public Vector4 bounceColor1 = new(0.3f, 0.85f, 1.0f, 1.0f);
    public Vector4 bounceColor2 = new(0.55f, 1.0f, 0.2f, 1.0f);
    public Vector4 bounceColor3 = new(1.0f, 0.2f, 0.75f, 1.0f);
    /// <summary>光（子の glowName）の濃さ（色の4つ目）</summary>
    public float glowAlpha = 0.6f;
```
`poweredGlowScale` と `glowName` は残す。

## 手順 2. `ShowPower` を書き換える
同じファイル。**`/// <summary>光の元の色と大きさ（最初に跳ねたときに覚える）</summary>` の行から、`ReadColor` の終わりの `}` まで**（`Vector4 glowColor;`・`ShowPower`・`ReadColor` の全部）を、丸ごと次に置き換える。`Power` の行と、その後ろの `AddScore` はそのまま。
```csharp
    /// <summary>光の元の大きさ（最初に跳ねたときに覚える）</summary>
    Vector3 glowScale;
    bool glowRead;

    /// <summary>跳ねた回数に合わせて、本体と光の色・光の大きさを変える（見た目だけ）</summary>
    void ShowPower()
    {
        // 色は回数ごとに決めた色へ一気に切り替える（少しずつ混ぜると、何回跳ねたか見分けにくい）
        Vector4 color = bounced switch
        {
            1 => bounceColor1,
            2 => bounceColor2,
            _ => bounceColor3,
        };
        SetColor(Entity, color);
        if (glowName.Length == 0 || Entity.FindChild(glowName) is not Entity glow) { return; }
        SetColor(glow, color with { W = glowAlpha });

        // 光の大きさは、跳ねるごとに少しずつ大きく（跳ね切ったとき poweredGlowScale 倍）
        if (!glowRead)
        {
            glowScale = glow.Transform.Scale;
            glowRead = true;
        }
        float t = bounces > 0 ? Math.Clamp((float)bounced / bounces, 0.0f, 1.0f) : 1.0f;
        Transform g = glow.Transform;
        g.Scale = glowScale * (1.0f + (poweredGlowScale - 1.0f) * t);
        glow.Transform = g;
    }

    static void SetColor(Entity entity, Vector4 c)
    {
        entity.SetComponentJson("MeshRenderer", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));
    }
```
> 保存したら、ログに `error CS` が無いこと・`reloaded scripts` を見る。消し残し（`ReadColor` や `glowColor` を使っている所）があるとエラーになる。

## 手順 3. 弾のプレハブ
**`Games/Sandbox/resources/prefabs/PlayerShot.json`** の2か所。

3-a. 本体（`PlayerShot`）の `MeshRenderer`:
置き換え前:
```json
        "MeshRenderer": {
          "model": "engine:cube",
          "color": [ 1.0, 0.95, 0.6, 1.0 ]
        },
```
置き換え後:
```json
        "MeshRenderer": {
          "model": "engine:sphere",
          "color": [ 1.0, 0.6, 0.15, 1.0 ],
          "shading": "unlit"
        },
```

3-b. 光（`Glow`）の `MeshRenderer` の `model`:
置き換え前:
```json
          "model": "engine:cube",
          "color": [ 1.0, 0.7, 0.2, 0.5 ],
```
置き換え後:
```json
          "model": "engine:sphere",
          "color": [ 1.0, 0.7, 0.2, 0.5 ],
```

## 手順 4. 台本 `shooter_bounce_power.json`
**`Games/Sandbox/resources/tests/shooter_bounce_power.json`**。光の色が「混ぜた色」から「決めた色」に変わるので、見る値を直し、本体の色も見る。

4-a. 説明（2行目）:
```json
  "description": "全方位シューティング ⑦ 跳ねるほど強い: 跳ねる前は 1・1回跳ねると 2・2回で 3（体力 3 の敵を1発で倒す）・跳ねるごとに本体と光の色が切り替わり、光が大きくなる",
```

4-b. 跳ねる前の色（`[ 1, 0.7, 0.2, 0.5 ]` を見ている行の**前**に1行足す）:
```json
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.MeshRenderer.color", "near": [ 1, 0.6, 0.15, 1 ], "tolerance": 0.001 },
```

4-c. 1回跳ねた後の色。置き換え前:
```json
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.MeshRenderer.color", "near": [ 1, 0.5167, 0.3167, 0.6333 ], "tolerance": 0.001 },
```
置き換え後:
```json
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.MeshRenderer.color", "near": [ 0.3, 0.85, 1, 1 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.MeshRenderer.color", "near": [ 0.3, 0.85, 1, 0.6 ], "tolerance": 0.001 },
```

4-d. 大きさ（`2.6667`）を見ている行の**後**に、絵を撮る行を足す（1回跳ねた弾の見た目を残す）:
```json
    { "screenshot": "logs/tests/shooter_bounce_power_1.png" },
```

4-e. 2回跳ねた後の色。`"at": "worldPosition.0", "less": -3` の行の**後**に2行足す:
```json
    { "expect": "entity.get", "args": { "name": "PlayerShot" }, "at": "components.MeshRenderer.color", "near": [ 0.55, 1, 0.2, 1 ], "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "Glow" }, "at": "components.MeshRenderer.color", "near": [ 0.55, 1, 0.2, 0.6 ], "tolerance": 0.001 },
```

---

## 軽い解説
- **`bounced switch { 1 => …, 2 => …, _ => … }`**: 値で選ぶ式（`switch` 式）。`_` は「それ以外」。`ShowPower` は跳ねた後にだけ呼ばれるので、`bounced` は 1 以上。
- **`color with { W = glowAlpha }`**: 構造体を写して、一部だけ替える書き方。元の `color` は変わらない。
- **`SetColor` を分けた**: 本体と光で同じ書き方をするので、1つの関数にした。小数を `FormattableString.Invariant` で書くのは ⑦ と同じ理由（国の設定で `0,5` にならないように）。

## 気をつけること
- **尾（`shot_trail` のエフェクト）は橙のまま。** 跳ねて色が変わっても尾は変わらないので、合わないと感じたら次の手で（エフェクトの色を C# から変える仕組みは今は無い。尾を色ごとに分けたエフェクトにして出し直す、などを考える）。
- 色を変えるときは、台本 `shooter_bounce_power` の見ている値も合わせて直す。
- `unlit` にすると陰影が無くなる。立体感がほしければ `toon` にして、`Material` で陰の色を調整する。

## 確かめ方
1. ログに `error CS` が無いこと。
2. `Games/Sandbox` で自動テスト（Debug と Development）:
```powershell
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
```
   終了コード 0。`logs/tests/shooter_bounce_power_1.png` で、1回跳ねた弾が水色の球になっていること。
3. 起動テスト（`-scene AL4_2_battle -smoke -frames 120 -screenshot logs/smoke.png`。終了コード 0）。
4. 手で触る: 橙 → 水色 → 黄緑 → 赤紫と、跳ねた瞬間に色が変わる。

## 文書の直し
- `docs/design/tests.md` の `shooter_bounce_power` の説明を「…跳ねるごとに本体と光の色が切り替わり（橙→水色→黄緑→赤紫）、光が大きくなる」に。
- `docs/history.md` の 2026-12-02 の行の後に1行: 「2026-12-02: 弾を球にし、跳ねた瞬間に本体と光の色を切り替える（橙→水色→黄緑→赤紫。Sandbox の `Shot` の `bounceColor1〜3`・`glowAlpha`。本体は `unlit`。ユーザーと決めた。`docs/impl/shooter_7b_bounce_color.md`）」。
