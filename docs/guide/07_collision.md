# 7. 当たり判定

（2026-11-08 時点）

## Collider を付ける
Inspector の **+ 部品を足す → Collider** で付けると、**押し離す（ぶつかって止まる）形**で始まる。
- 動かす部品（`CharacterBody`・`CommandMove`）がある物は **動かされる** ✓、無い物（壁・床）は ✗。
- `CharacterBody` がある物は、足元が位置に来るカプセル。無い物は `engine:cube` と同じ大きさの箱。
- 弾や拾い物のように「当たりを知るだけ」にしたい物は、**押し離す** を外す。

ファイルに書くときは次の形（書かなかったキーは、押し離す ✗・動かされる ✓・当たる相手 `*`）。
```json
"Collider": { "shape": "sphere", "radius": 0.3, "layer": "PlayerBullet", "hits": [ "Enemy", "Wall" ], "sweep": true }
```
| 形（`shape`） | 値 | 中身 |
|---|---|---|
| `sphere` | `radius` | 球。`sweep` で速い物がすり抜けない |
| `capsule` | `radius`・`height` | 縦に立つカプセル（人の体） |
| `aabb` | `size` | 回らない箱（床・壁） |
| `obb` | `size` | 回る箱 |
- `center` で形をずらせる。大きさは Transform の拡大に付いていく。

## 何に当たるか（レイヤー）
- 自分の種類を `layer`（`Player`・`Wall`・`Coin`…）、当たりを知りたい相手を `hits` に書く（`"*"` で全部）。
- **当たりを知らされるのは、相手のレイヤーを `hits` に書いた側だけ。** 弾が `Enemy` を書けば弾だけが知る。両方知りたいなら両方に書く。
- Inspector では、**レイヤー** は右の ▼ から、**当たる相手** は一覧のチェックで選べる。一覧に出るのは、シーンとプレハブの Collider にあるレイヤーの名前。まだどこにも無い名前は、レイヤーの欄か、一覧のいちばん下の欄に打つ。
- 当たる相手に、どこにも無い名前（`wall` と `Wall` の打ち間違いなど）があると、橙の文字で知らせる。大文字と小文字は別の名前。

## 押し離す（めり込まない）
- `solid` どうしは重ならないように押し離す（どちらかが相手を `hits` に書いていれば）。
- `movable: false` の側は動かない（壁）。両方動けるなら半分ずつ。
- 弾や拾い物は `solid` にしない（当たりを知るだけ）。

## C# で受ける
```csharp
public override void OnHitEnter(Hit hit) { ... }  // 触れた瞬間
public override void OnHitStay(Hit hit) { ... }   // 触れている間
public override void OnHitExit(Hit hit) { ... }   // 離れた
```
- 呼ばれるのは次の更新の Update の直前（1フレーム遅れるが、毎回同じ順なので同じ入力なら同じ結果）。
- 今触れている相手の一覧は `Entity.Hits`。

## こちらから調べる（光線・範囲）
接地・視線・ロックオン・範囲攻撃に。Collider に触れていなくても調べられる。
```csharp
// 目の前 10m に壁か敵があるか。いちばん近い物が返る（無ければ null）。自分は ignore で除く
RayHit? hit = Physics.Raycast(eye, Transform.Forward, 10.0f, "Wall,Enemy", ignore: Entity);
if (hit is RayHit h) { Debug.Log($"{h.Entity.Name} {h.Distance} {h.Point} {h.Normal}"); }

// 5m 以内の敵を全部
foreach (Entity enemy in Physics.OverlapSphere(Transform.Position, 5.0f, "Enemy")) { ... }
```
- 3つ目の文字はレイヤーを `,` で区切ったもの（空なら全部）。
- 調べるのは**前の判定の形**（`OnHit*` と同じ時点）。`enabled` が false の物と、出した直後でまだ判定していない物は当たらない。
- 始点が形の中なら距離 0（自分のカプセルの中から撃つときは、自分を `ignore` で除くかレイヤーで分ける）。
- 当たるのは Collider だけ。モデルの三角形は見ない。

## 形を見る
- **選んでいる物の形は、いつも線で出る**（止めている間も。形や大きさをいじると線が付いてくる）。
- 全部を出すのは、Hierarchy のいちばん上の行の **当たり判定**、または Collider の Inspector の **全部の当たり判定を見せる**（どちらも同じ切り替え）。
- モデルの中に埋まった所・箱の面と重なる所は、薄く透けて見える。
- 色: 赤 = 触れている、緑 = 押し離す、水色 = 当たりだけ。
- シーンの `"systems"` に `ColliderGizmo` が要る（Collider を付けると自動で入る）。

## 例（Sandbox）
- 壁 `Wall`（aabb・solid・動かない）、プレイヤー `Box`（obb・solid・当たる相手 Wall, Crate, Coin）、弾 `Shot`（sphere・sweep・当たる相手 Coin, Wall, Crate）。

## くわしく
`docs/design/collision.md`
