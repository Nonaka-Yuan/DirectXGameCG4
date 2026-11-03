# エフェクト（粒とメッシュの演出）

火花・爆発・たき火・ブースターのような「見た目だけの演出」を、JSON のファイルで作って名前で出す仕組み。
手本は **Effekseer のノードの木**（1つのノード＝1つの出口、子は親の粒1つごとに出る）。時間はフレームで書く。

## なぜこの形か（2026-11-03 にユーザーと決めた）
- 作りたいのは「粒＋メッシュ」（斬撃の軌跡・広がる輪・破片）。Effekseer は描き方の種類（Sprite・Ribbon・Ring・Model）を最初から持つ木の作りで、ちょうど合う。
- **フレームで書く**のは、格闘・アクションの発生・硬直（フレーム）と絵を合わせやすいから（`time.md`）。キーには単位を書き、秒でも書ける（`lifeFrames` / `lifeSeconds`）。
- 将来 VFX Graph のようにするときは、ノードの「動き」を Niagara のようなモジュールにし、その中身をノードで書けるようにして伸ばす。
- **見た目だけ。** 粒の場所はゲームのロジックから読まない（MVC の View 側）。当たる物はエンティティと `Collider` で作り、エフェクトはそれに付ける。
  - エフェクトを派手にしても、技の当たる範囲は変わらない
  - GPU の粒は CPU からすぐには読めない（2フレーム遅れ）
  - エフェクトを切っても・軽くしても、ゲームの結果は同じ（テストも左右されない）

## 形
```
resources/effects/**/hit_spark.effect.json  ──EffectLibrary（名前で引く・書き換えを見て読み直す）──┐
                                                                                          ▼
EffectEmitter 部品（effect・loop・playOnStart・destroyWhenDone・seed）── Effects システム
    Update: 出す・やめる・やり直し・EffectInstance::Advance（CPU で粒を進める）
    Draw:   粒を読んで、描き方ごと（EffectSprite / EffectRing / EffectModel / EffectRibbon）にまとめて描く（Render の後・深さは見るが書かない）
C#: Effect.Play("hit_spark", 位置, 向き) → 終わったら消えるエンティティを作る
```
| ファイル | 中身 |
|---|---|
| `ECS/Effects/EffectAsset.*` | ファイルの中身（値の4つの形・ノード）と読み込み・知らないキーの報告・名前で引く表 |
| `ECS/Effects/EffectInstance.*` | 動いているエフェクト1つ（出口と粒。CPU だけ） |
| `ECS/Effects/EffectComponent.*` | `EffectEmitter` 部品 |
| `ECS/Effects/EffectSystem.*` | `Effects` システム（進める・描く）と `Play` |
| `ECS/Effects/EffectDrawer.*` | 粒を描く役（描き方ごとにまとめる）。Effects システムとエディタのプレビューが1つずつ持つ |
| `shaders/EffectCommon.hlsli` | 4つの描き方で共有する見た目の並び（Surface）とカメラ |
| `shaders/EffectSurface.PS.hlsl` | 見た目の計算（絵・やわらかい形・縁の光・ディゾルブ）。PS は1つ |
| `shaders/Effect{Sprite,Ring,Model,Ribbon}.VS.hlsl` | 描き方ごとの形。板と輪は番号から作り、モデルは頂点、帯は CPU が作った頂点を読む |

## ファイルの書き方
```json
{
  "time": "game",
  "nodes": [
    {
      "name": "Sparks",
      "spawn": { "delayFrames": 0, "count": 24, "intervalFrames": 0, "perSpawn": 1 },
      "shape": { "type": "sphere", "radius": 0.05, "direction": [0, 1, 0], "spreadDegrees": 180, "radial": false },
      "follow": "spawn",
      "lifeFrames": { "random": [12, 24] },
      "speed": { "from": { "random": [6, 11] }, "to": 0, "ease": "out" },
      "velocity": [0, 0, 0],
      "gravity": [0, -9.8, 0],
      "size": { "from": 0.06, "to": 0 },
      "rotation": 0,
      "color": { "curve": [[0, [1, 0.8, 0.4, 1]], [1, [1, 0.3, 0.1, 0]]] },
      "intensity": 8,
      "renderer": { "type": "sprite", "texture": "", "blend": "add", "align": "velocity", "stretchSeconds": 0.04 },
      "children": [ { "name": "Trail", "spawn": { "count": -1, "intervalFrames": 1 }, "lifeFrames": 8 } ]
    }
  ]
}
```
### 値の4つの形（`speed`・`velocity`・`size`・`rotation`・`angles`・`scale`・`dissolve`・`color`・`intensity`・`life`・輪の半径と開き）
| JSON | 形 |
|---|---|
| `1.5` / `[1, 0, 0]` | 固定 |
| `{"random": [a, b]}` | 範囲（粒が出るときに1つ選ぶ。ベクトルは成分ごと、色は2色の間を1つの割合で） |
| `{"from": a, "to": b, "ease": "out"}` | 寿命の始め → 終わり。a・b も `{"random": ...}` にできる。ease は linear / in / out / inOut |
| `{"curve": [[0, a], [0.3, b], [1, c]]}` | 寿命の割合（0〜1）の点を直線でつなぐ |
`life` は固定か範囲だけ。

### キー
| キー | 中身 |
|---|---|
| `time` | `"game"`（スロー・ヒットストップが効く。既定）/ `"ignoreHitStop"`（スローだけ効く。ヒットの光だけ動かす）/ `"unscaled"` |
| `spawn` | `delay`・`interval`（Frames / Seconds）・`count`（-1 で終わり無く。間隔が要る）・`perSpawn`。間隔 0 なら delay の時にまとめて |
| `shape` | `type`（point / sphere / circle（XZ の円）/ box）・`radius`・`surface`・`size`（箱）・`offset`・`direction`・`spreadDegrees`（円すいの開き。180 で全方向）・`radial`（中心から外へ） |
| `follow` | `"spawn"`（出た所から親と離れて動く。軌跡が残る）/ `"always"`（親に付いて動く。場所・速度は親のローカル） |
| `speed` | `direction` に沿った速さ（m/秒） |
| `velocity` / `gravity` | 足す速度（m/秒）・重力（m/秒²） |
| `size` / `rotation` / `color` / `intensity` | 大きさ（板の一辺・モデルの倍率・帯の幅。m）・板の画面の中の回転（度）・色（sRGB と不透明度）・明るさの倍率（1 を超えるとブルームでにじむ） |
| `angles` / `scale` | 輪・モデル・帯（local）の向き（度のオイラー角 X→Y→Z。親の向きに重ねる。寿命で変えると回る）・伸び（輪とモデルに掛ける） |
| `dissolve` | 溶けて消える割合（0〜1）。寿命で 0 → 1 にすると模様に沿って崩れる |
| `renderer` | 描き方と見た目の項目（下の表） |
| `children` | 子のノード。親の粒1つごとに出口を持ち、親の粒が消えると出すのをやめる |
### 描き方（`renderer.type`）
| 描き方 | 形 | 描き方だけのキー |
|---|---|---|
| `sprite`（既定） | カメラを向く板。絵が無ければやわらかい丸 | `align`（camera / velocity: 動く向きに伸びる線の火花）・`stretchSeconds` |
| `ring` | 寝た輪（粒のローカルの XZ）。絵が無ければ幅の真ん中が濃い帯。u は周、v は内→外 | `innerRadius`・`outerRadius`（m）・`arcDegrees`（360 で丸ごと、小さいと扇）。値の4つの形が使える |
| `model` | モデルを粒として（MeshRenderer と同じ名前）。絵を決めなければモデルの色の絵 | `model`（"engine:sphere" など） |
| `ribbon` | 同じ出口の粒を出た順につないだ帯（新しい所が u = 0）。動く親から毎フレーム出すと軌跡になる | `align`（camera: 幅がカメラを向く / local: 幅が粒の上（+Y）の向き。剣の刃に沿わせる） |
| `none` | 描かない（子を出すだけのノード） | |

### 見た目の項目（どの描き方にも効く。`renderer` の中）
| キー | 中身 |
|---|---|
| `texture` / `blend` | 絵（`engine:` でエンジンの resources、ほかはゲームのフォルダから）・`add`（光）/ `normal`（煙） |
| `uvScroll` | 絵を流す速さ `[u, v]`（1 秒に絵の何枚分）。帯や輪の絵を流して勢いを出す |
| `flipbook` | パラパラ漫画 `{columns, rows, count?, overLife?, fps?}`。既定は寿命の間に1回通す。`fps` を書くとその速さで繰り返す |
| `dissolveEdgeWidth` / `dissolveEdgeColor` / `dissolveEdgeIntensity` | 溶ける縁の幅・色・明るさ（模様は形の中の位置から作るので、絵が無くても溶ける） |
| `rimPower` / `rimIntensity` / `rimAlpha` | 縁だけ光る（輪・モデル。面がカメラに対して横を向く所ほど）。`rimAlpha` で縁ほど不透明（バリア） |

`_` で始まるキーはメモ。**それ以外の知らないキーは問題として報告する**（打ち間違いが黙って既定値になるのを防ぐ）。

## 決まり
- **時間は固定の刻みで進め、粒は「毎秒の値 × 秒」。** 1回の更新で進むフレーム数は `time` で決まる（`FrameDelta` / ヒットストップ無視 / 実時間）。エディタで止めている間は進めない。
- **乱数は種から作る。** 粒の種 = 出口の種と出した順、出口の種 = エフェクトの種とノード（と親の粒）。エフェクトの種は `seed`（0 ならエンティティの番号と出した回数）。同じ種・同じ進め方なら毎回同じ絵（テスト・プレビューが毎回同じ）。
- 刻みの途中で出た粒は、その分だけ進めて出す（細かい間隔で出しても同じ所に重ならない）。
- ノードは親が先に並ぶ。親の枠（親の粒のワールドの場所）を写してから子の粒の場所を出すので、孫まで同じ更新で付いてくる。
- 粒の上限は1つのエフェクトで 4096（`EffectInstance::kMaxParticles`）、1回の描画で 16384 枚。超えた分は出さない・描かない（ログに1回）。
- 描く順は「半透明（`normal`）を奥から → 加算（`add`）を絵ごと」。深さは見るが書かない。メッシュの半透明の物とは前後を比べない（いつもメッシュの上）。
- **ファイルを書き換えると、0.5 秒以内に読み直して、動いているエフェクトを頭からやり直す**（`[Effect] reloaded` がログに出る）。エディタができるまでは、JSON を直して見る。
- **エンティティが消えても、出ている粒は寿命まで動かす**（新しくは出さない。弾の尾が弾の消えた瞬間に消えないように）。最後のワールドの場所に残る。エディタで止めたら捨てる。数は窓口の `effect.stats` の `orphans`。
- 粒の向き（輪・モデル・帯）: `follow` が "spawn" なら出た時の親の向き、"always" なら今の親の向きに、`angles` を重ねる。子のノードの親（粒）は向きを持たない（場所だけ）。
- 絵は繰り返して読む（`uvScroll` のため）。パラパラ漫画と `uvScroll` を一緒に使うと隣のコマが見えるので、どちらか一方に。
- `destroyWhenDone` の物（`Effect.Play`）は、終わったらエンティティごと消える（予約）。`loop` の物は終わったら種を変えて頭から。終わり無く出す出口（count -1）は終わらない。

## 使い方
- 置いたままにする: エンティティに `EffectEmitter {"effect": "campfire", "loop": true}`。シーンの `"systems"` に `"Effects"` を **Render の後・UI の前**に入れる。
- 一発出す（C#）: `Effect.Play("hit_spark", hit.Point)`、向きも決めるなら `Effect.Play(name, pos, rot)`。やめるのは `Effect.Stop(entity)`。
- エディタ: メニューバーの Effect から（`docs/design/effect_editor.md`）。手で JSON を書いても、エディタで開いて直せる（同じファイル）。
- 窓口: `effect.list` / `effect.play {effect, position?, rotation?}` / `effect.stop {name}` / `effect.state {name, particles?: N}` / `effect.stats`（`docs/design/remote_console.md`）。
- Sandbox の例:
  - `hit_spark`（弾が当たった所。`Shot.cs`。線の火花と、火花ごとの尾＝子のノード）・`campfire`（main の Campfire）
  - `land_ring`（着地。`BoxHop.cs`。ring・flipbook（`effects/textures/burst_4x4.png`）・土ぼこり）
  - `shot_trail`（Shot のプレハブの EffectEmitter。ribbon）・`barrier`（model の球に縁の光とディゾルブ、回る ring）
  - `tests/test_rise`（台本 `effects.json` 用）。描き方の台本は `effect_shapes.json`

## まだ無いもの（作る順）
1. 子を持たない Sprite のノードを GPU で動かす（数万粒）。今の `2D/GPUParticle` を作り直して使う
2. 動きのモジュールの中身をノードで書く（Niagara 風）、シェーダのノード
（エフェクトエディタの窓は 2026-11-03 に入った。`docs/design/effect_editor.md`）
- 地面との境をなじませる（ソフトパーティクル。今は板が地面に刺さるとまっすぐ切れる）
- 子の粒が親の粒の向きを受け継ぐ（今は場所だけ）
- 粒の位置の、描画ごとの補間（今は更新の値をそのまま描く）
- 粒に光を当てる（煙が暗く見える。今は光の計算をしていない）
