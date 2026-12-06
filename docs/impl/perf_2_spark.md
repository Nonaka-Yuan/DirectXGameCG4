# 重さの直し ② 当たりの火花の尾を GPU で動かす

弾が増えると重くなる件の候補 B（当たりの火花）。`perf_1_hierarchy.md`（A）の続き。
**C++ は触らない。エフェクトの JSON に 1 行ずつ足すだけ。** 見た目は変わらない。

## 何を・なぜ

### 何が重いか
`hit_spark`（と跳ねた弾の色違い `hit_spark_1`〜`3`）は、1 回出すと
- 光る玉 1 つ（`Flash`）
- 線の火花 24 粒（`Sparks`）
- **火花の 1 粒ごとに、毎フレーム尾の粒を 1 つ出す（`Trail`。寿命 8 フレーム）**

なので、生きている粒の 9 割近くが尾（24 粒 × 尾 8 つくらい ≒ 200 粒）。弾は壁で跳ねるたびにこれを出すので、弾が 200 発あると画面に 1 万 6 千粒を超える。
CPU の粒は 1 粒ずつ「動かす → 曲線で大きさ・色を出す → 描く表に詰める」を CPU でしている。これが Development で重さの大半だった。
さらに、エフェクトの絵の表は 16384 枚まで（`EffectDrawer.cpp` の `kMaxInstances`）で、それを超えた粒は**黙って描かれない**。弾 200 発ではもう上限に当たっていた（`effect.stats` の `drawn` が 16592）。

### どう直すか（測って選んだ）
Development で `shooter_test` に弾を出して跳ね続けさせ、1 フレームの時間（ms）を測った。60fps の上限は 16.7ms。

| 火花の形 | 弾 100 | 弾 200 | 弾 400 | 描いた CPU の粒（弾 200） |
|---|---|---|---|---|
| 今（尾も CPU） | 16.7 | **25.1** | **63.2** | 16592（上限） |
| **尾だけ GPU（これにする）** | 16.7 | **16.7** | 45.4 | 2791（＋GPU の粒 17947） |
| 尾なし（火花を長く伸ばして代わりに） | 16.7 | 16.7 | 41.8 | 2756 |
| 尾なし＋火花 12 粒 | 16.7 | 16.7 | 39.6 | 1503 |
| 火花を出さない（比べるため） | — | 16.7 | 23 | 0 |

- 3 つの案は、どれも弾 200 発で 60fps に戻る。弾 400 発での差は小さい（40〜45ms）。
- そこで、**見た目がまったく変わらない「尾だけ GPU」** にする。並べて撮って、同じに見えることを確かめた。
- 弾 400 発で残る重さ（火花なしでも 23ms）は、当たり判定（全部の組を調べている）や弾ごとのエンティティの数。そちらは候補 C・D で別に直す。

### なぜ尾だけ GPU にできるのか
エンジンの GPU の粒（`docs/design/effects.md` の「GPU の粒」）には次の決まりがある。
- 子を持たない sprite だけ。
- follow は spawn だけ。
- 親は CPU のノードでよい。親の粒ごとに GPU の粒を出せる。

`Trail` は子を持たない sprite で、follow を書いていない（既定の spawn）。なので `"simulation": "gpu"` を足すだけで GPU に移る。
親の `Sparks`（24 粒）は CPU のまま。CPU がするのは「この火花の所から尾を 1 つ出して」という頼み（`GpuEmit`）を毎フレーム書くことだけになる。尾を動かす・描く表を作るのは GPU が並列にする。

`Sparks` も GPU にしたくなるが、`Trail` を子に持っているのでできない（子を持つノードは CPU だけ）。尾が粒の 9 割なので、尾だけで十分。

### 気をつけること（調べて、問題ないと分かったこと）
- **GPU の粒と CPU の粒は奥からの順に並ばない**（GPU が先に描かれる）。尾も火花も加算（`blend` の既定が `add`）なので、順番が変わっても色は同じになる。
- **GPU の粒のバッファは、最初に GPU のノードを見たときに作る**（約 40 MB）。最初の当たりで 1 回だけ。
- **Debug はシェーダの最適化が切れていて、GPU の粒が遅い**（10 万粒で 37fps）。弾 200 発でも 1 万 8 千粒くらいなので足りる。
- **曲線は 33 点の表に直る**。尾の `size` と `color` は `from`→`to` の直線なので変わらない。
- **乱数の決まりは CPU と同じ**。同じ種なら同じ値になる。
- **CI の WARP（遅い GPU の代わり）でも動く**。台本で出す火花は数回だけで、`effect_gpu` の 500 粒より少ない。

## 変えるファイルと場所

`Games/Sandbox/resources/effects/` の 4 つ。どれも `Sparks` の `children` の中の `Trail` に 1 行足す。

| ファイル | 使う所 |
|---|---|
| `hit_spark.effect.json` | 跳ねていない弾の当たり（`Shot.hitEffect`）・ロボットの攻撃（`robot.moves.json`） |
| `shot/hit_spark_1.effect.json` | 1 回跳ねた弾（水色） |
| `shot/hit_spark_2.effect.json` | 2 回跳ねた弾 |
| `shot/hit_spark_3.effect.json` | 3 回以上跳ねた弾 |

エディタのエフェクトエディタでも直せる（ノードの「GPU で動かす」→ 計算を gpu に）。ただ 4 つとも同じ直しなので、JSON を書き換える方が早い。

## 書くコード

### 1. 4 つの `Trail` に `"simulation": "gpu"` を足す
4 ファイルとも同じ場所。`"name": "Trail",` の次の行に足す。

```json
      "children": [
        {
          "name": "Trail",
          "simulation": "gpu",
          "spawn": { "count": -1, "intervalFrames": 1 },
```

足すのは `"simulation": "gpu",` の 1 行だけ。ほかの行（色・寿命など）はファイルごとに違うので、そのまま残す。

### 2. `hit_spark.effect.json` の説明を直す
いちばん上の `description` を置き換える。

```json
  "description": "弾が当たった所の火花（一発）。光る玉が一瞬ふくらみ、線の火花が飛び散って落ちる。火花の1粒ごとに短い尾を引く（尾は数が多いので GPU で動かす）",
```

`shot/hit_spark_1`〜`3` の説明は「hit_spark の色違い」なので、そのままでよい。

### 3. 台本: 尾が GPU で出て、終わると消えることを確かめる
`Games/Sandbox/resources/tests/effects.json` の hit_spark の所（`"log": "hit_spark: ..."` から `entity.get` の `not found` まで）を置き換える。

```json
    { "log": "hit_spark: a flash and 24 sparks on the cpu, each spark leaves a trail on the gpu, gone after about half a second" },
    { "do": "effect.play", "args": { "effect": "hit_spark", "position": [ 0, 1, 2 ] } },
    { "wait": 0.0167 },
    { "expect": "effect.state", "args": { "name": "hit_spark" }, "at": "particles", "greater": 24 },
    { "wait": 0.1 },
    { "expect": "effect.stats", "at": "gpuAlive", "greater": 0 },
    { "screenshot": "logs/tests/effects_hit_spark.png" },
    { "wait": 1.0 },
    { "expect": "entity.get", "args": { "name": "hit_spark" }, "error": "not found" },
    { "expect": "effect.stats", "at": "gpuAlive", "equals": 0 },
```

- `effect.state` の `particles` は CPU の粒だけを数える（`EcsSceneCommands.cpp` の `AliveCount()`）。尾が抜けて 25（光る玉 1 ＋ 火花 24）になる。それでも `greater: 24` で通る。
- `gpuAlive` は GPU から 2 フレームくらい遅れて読む。0.1 秒（6 フレーム）待ってから見る。
- main シーンの GPU の粒は、この hit_spark だけ（たき火は CPU）。なので「0 より多い」で、尾が GPU に出たと分かる。
- 終わった後の `gpuAlive` が 0 なのは、尾が残り続けていないかの確認。

### 4. 文書
**`docs/design/effects.md`**（121 行目あたり、Sandbox の例）: `hit_spark` の説明を置き換える。

```markdown
  - `hit_spark`（弾が当たった所。`Shot.cs`。線の火花と、火花ごとの尾＝子のノード。尾は GPU。弾が多いと尾が粒の 9 割になり CPU で重かったため（2026-12-06））・`campfire`（main の Campfire）
```

**`docs/guide/10_effects.md`**: 頭の日付を `（2026-12-06 時点）` にする。「たくさん出す（GPU の粒）」の箇条書きの最後（`- 見本は ...` の行）の次に、1 行足す。

```markdown
- **一部のノードだけ GPU にもできる。** 親の粒ごとに毎フレーム出す尾のように、数が多い子のノードだけ `"simulation": "gpu"` にすると、見た目はそのままで CPU が軽くなる（例: `hit_spark` の `Trail`。親の `Sparks` は子を持つので CPU のまま）。
```

足したら `node project/tools/guide/build.mjs` で HTML を作り直す。

**`docs/history.md`**: いちばん下に 1 行足す。

```markdown
- 2026-12-06: 弾が増えると重い件 ② 当たりの火花（`hit_spark`・`hit_spark_1`〜`3`）の尾（子の `Trail`）を GPU の粒にした（JSON だけ）。尾が粒の 9 割で、Development の弾 200 発で 25ms・絵の上限 16384 に当たっていたのが 16.7ms に。尾なし・火花を減らす案も測ったが、差が小さいので見た目の変わらない方にした。手順書 `docs/impl/perf_2_spark.md`。
```

## 軽い解説
- **CPU の粒と GPU の粒の違い。** CPU の粒は 1 粒ずつ順番に計算する。C# や台本から場所を読める・子を持てる・帯（ribbon）やモデルで描ける、と自由が利く。GPU の粒は何万粒でも並列で動くが、場所を CPU から読めない。描き方も sprite だけで、子を持てない。
- **「数が多くて、見た目だけで、子を持たない」ノードは GPU に向いている。** 尾はちょうどそれに当たる。親（火花）が CPU のままでも、親の粒ごとに GPU の粒を出せる。なので、木の葉の部分だけを GPU に移せる。
- **エフェクトの重さは「1 回に出る粒の数 × 同時に出ている数」で決まる。** 1 回 200 粒は 1 つだけなら軽い。弾が跳ねるたびに出るので、同時に何十個も重なって効いていた。似たエフェクトを作るときは、`effect.stats` の `drawn`（CPU で描いた粒）と `gpuAlive` を見るとよい。
- 絵の上限（16384 枚）を超えた分は、今はログも出さずに描かれない。これを「問題」として知らせるかは別の話（今回は触らない）。

## 確かめ方
C++ を触らないので、この手順だけならビルドは要らない（JSON は書き換えると読み直される）。A（`perf_1_hierarchy.md`）の直しと一緒に確かめるなら、先に A のビルドを通す。

1. 自動テスト: `Games/Sandbox` で `EwanEditor.exe -game Sandbox -test resources/tests`（Debug と Development）。全部通ること。とくに `effects`（GPU の尾が出て消える）・`shooter_bounce_effects`（跳ねた色の火花）・`editor/effect_editor`（エディタで hit_spark を開く。`-test resources/tests/editor`）。
2. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`（終了コード 0）。
3. 見た目: `shooter_test` か `AL4_2_battle` で撃ち、壁や敵に当たった所に、前と同じ尾の付いた火花が出ること。ログに `simulation "gpu" works only ...` などの `[Problem]` が出ていないこと（守っていないと CPU に戻して知らせる）。
4. 重さ: Claude に「測って」と言えば、上の表と同じ測り方で比べる（Development の弾 200 発が 16.7ms になれば直っている）。
