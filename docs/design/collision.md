# 当たり判定（Collider と Collision）

エンティティに `Collider` を付けると、ほかの Collider と重なったかが分かり、`solid` どうしは押し離されます。C# では Behaviour の `OnHitEnter` / `OnHitStay` / `OnHitExit` で受け取ります。
ThrustLimit の機体の押し合い（円柱）・弾（前フレームからの線分）・格闘（球）を、ECS の部品1つで書けるようにするためのもの。

## 形
| `shape` | 値 | 中身 |
|---|---|---|
| `sphere` | `radius` | 球。`sweep: true` で前の判定の位置からの線分で判定（速い弾がすり抜けない） |
| `capsule` | `radius`, `height` | ローカルの Y に立つカプセル。`height` は丸い端を含めた全体 |
| `aabb` | `size` | 回らない箱。Transform の回転を無視し、ワールドの軸に沿ったまま |
| `obb` | `size` | 回る箱 |

- `center` はローカルのずれ。大きさは Transform の拡大に付いていく（球の半径は X/Y/Z の大きいほう、カプセルの太さは X/Z の大きいほう）。
- 計算の中では2種類しかありません。**カプセル（球は長さ0のカプセル、sweep の球も前の位置からのカプセル）と箱（AABB は向きがワールドの軸の OBB）**。組み合わせは カプセル×カプセル・カプセル×箱・箱×箱 の3通り（`Physics/ShapeContact.cpp`）。形を足すときは、まずこの2つのどちらかで表せないかを考える。

## 何に当たるか（`layer` と `hits`）
```json
"Collider": { "shape": "sphere", "radius": 0.3, "layer": "PlayerBullet", "hits": [ "Enemy" ], "sweep": true }
```
- 自分の層の名前を `layer` に、当たりたい相手の層を `hits` に書く（`"*"` で全部。既定は `["*"]`）。
- **当たりを知らされるのは、相手の層を `hits` に書いた側だけ。** 弾が `Enemy` を書けば、弾だけが知る（敵は弾を知らなくてよい）。両方が知りたければ両方に書く。
- 層の表のファイルは無い（部品ごとに書く、とユーザーと決めた。2026-10-30）。同じ設定を何体にも書くことになったら、プレハブの仕組みで解決する。
- ThrustLimit の「陣営」（自分の弾が自分に当たらない）は、層を `PlayerBullet` / `EnemyBullet` に分けて表す。

## 押し離し（`solid` と `movable`）
- `solid` どうしで、どちらかが相手の層を `hits` に書いていれば、重ならないように押し離す。
- 両方動けるなら半分ずつ。`movable: false` の側は動かず、相手が全部引き受ける（壁）。**親の付いたものは動かさない**（ローカルとワールドがずれるため。動かない側として扱う）。
- 押す量はめり込みの全部（1回で離す）。3体以上の団子は1回では解けないので、2回繰り返す。残りは次のフレームで解ける。
- 弾や拾い物は `solid` にしない（当たりを知るだけ）。

## 1回の更新の流れ（`ECS/Collision/CollisionSystem.cpp`）
1. Transform のワールド行列から形を作る（`enabled` が false、値がおかしい物は除く）。
2. 全部の組（作った順に i < j）を、囲む箱で絞ってから調べる。**押す前の位置で**調べるので、めり込みの深さが分かる。
3. `solid` どうしを押し離す。動いたら Transform の行列を作り直す（押された結果がそのフレームの画面に出る）。
4. 前の判定と比べて Enter / Stay / Exit を付け、各 Collider の `runtime.hits` に入れる。

### なぜこの順番か
- **`"systems"` には Transform の後・Camera の前に置く**（`... "Behaviours", "Transform", "Collision", "Camera", "Render"`）。ワールドの位置（親子も含めて Transform が作る）で判定するため。
- 当たりを読むのは**次の更新の** Behaviours。反応は1フレーム遅れるが、動かす → 判定 → 反応 の順が毎回同じなので、同じ入力なら同じ結果になる（格闘ゲームのヒット判定と同じ考え方）。
- 押し離した直後は、ちょうど触れている距離になる。そのままだと「当たっていない」になって Enter と Exit が毎フレーム入れ替わるので、`1e-3` だけ離れていても触れているとみなす（`kContactSlop`）。

## C# での受け取り
```csharp
public sealed class Coin : Behaviour
{
    public override void OnHitEnter(Hit hit) { Debug.Log($"touched {hit.Other.Name}"); }
}
```
- `OnHitEnter` / `OnHitStay` / `OnHitExit(Hit hit)` は Update の直前に呼ばれる。`Hit` は `Other`（相手）・`Normal`（**自分を相手から離す向き**）・`Point`（だいたいの位置。見た目用）・`Depth`（押す前のめり込み）。
- 今当たっている相手の一覧は `Entity.Hits`。
- OnHit* を1つも書いていない型には、当たりを聞きに行かない（境目を渡る回数を増やさないため）。
- 境目は `NativeApi.GetHits` の1つだけ（`ScriptInterop.h` と `Interop.cs` の末尾）。

## こちらから問い合わせる（`ECS/Collision/PhysicsQuery`）
C# の `Physics.Raycast` / `Physics.OverlapSphere`、窓口の `physics.raycast` / `physics.overlap`。接地・視線・ロックオン・範囲攻撃のため。
- **見るのは前の Collision の形（`runtime.shape`）。** Behaviours に見える世界を `OnHit*` と揃えるため。今の Transform から作り直さない（行列も前の更新のものなので、どのみち同じ時点になる）。
- 無効な物と、まだ判定していない物は当たらない。
- 層は `,` で区切った文字（境目を渡るのは文字のポインタだけ。呼ぶたびに分けるが、呼ぶ回数は多くない前提）。
- 光線の計算は `Physics::Raycast`。形の2種類（カプセル・箱）で閉じた式で解くので、同じ入力なら同じ結果。始点が中なら距離 0・向きは光線の逆（面が決まらないため）。
- 組を絞る仕組みは無く、全部の Collider を見る（判定と同じ）。

## 歩く物
重力・床・壁・坂・段差は `CharacterBody`（`docs/design/character.md`）。Collision は動く物どうしの押し合いを受け持つ。

## 形を線で見る（`ColliderGizmo`）
- シーンの `"systems"` に `"ColliderGizmo"` を足すと使える（並び順はどこでもよい）。見せるかは、エディタの ECS パネルの **Show colliders**、または窓口の `debug.colliders {"on": true}`。既定は消えている（起動テストの絵に線を入れないため）。
- 色: **赤** = 触れている（自分の `hits` で何かと当たっている）／**緑** = `solid`／**水色** = すり抜ける。`hits` が空の物（壁など）は、相手が触れていても赤にならない。
- `Collision` が Update で作った形（`runtime.shape`）を読むだけの View。判定の計算をやり直さないので、見えている線＝判定に使った形。
- 線の描き方（エンジンの仕組み）: どのシステムも `Draw` の中で `PrimitiveDrawer` に線を積むだけ。**積んだ線は、エンジンがゲームの描画のあとにまとめて描く**（`Application.cpp`）。カメラは `RenderSystem` が `SetViewProjection` で渡す。だからシステムの並び順に左右されない。
- 線は深さを見る（物の裏に回った線は隠れる）。模型の辺とちょうど重なる線は細く見える。

## 確かめ方
- 窓口の `collision.hits {name}` で、最後の判定の当たり（相手・段階・向き・深さ）が読める。
- 形を目で見るなら `debug.colliders {"on": true}` のあと `screenshot`。
- 当たりは1フレームで変わるので、窓口で「動かして → 待って → 読む」と、読んだときには Exit を過ぎていることがある。1フレームだけの当たりを確かめたいときは、C# の OnHitEnter でログに出して `log.tail` で読む。
- Sandbox のシーンに、壁（回った OBB・動かない）・木箱（AABB・押せる）・コイン（球・すり抜ける）を置いてある。箱の `TouchTint` が、触れている間だけ色を変える。
- 2026-10-30 に確かめた値: 壁に正面から押し込むと面から 0.7504（理論 0.75）で止まる／箱と木箱はちょうど半分ずつ離れる／カプセルどうしは半径の和ちょうどで止まり高さは変わらない／sweep の有無で、飛び越えた弾が当たる・当たらない／`shape` の打ち間違いは問題として数えられる。

## まだ無いもの・気をつけること
- **組は全部調べる**（N² を囲む箱で絞るだけ）。数百体を超えて重くなったら、空間を格子に区切る方式に替える。
- 箱×箱・カプセル×箱の**当たった位置はだいたい**。挙動の根拠にしない。
- `sweep` は球だけ。押し離しは sweep を使わない（今の位置で押す）。速い `solid` は壁を抜けることがある。
- ThrustLimit の円柱（高さが離れたらすれ違う）は、縦のカプセルで近い動きになるが、真上に乗ったときは縦に押される。横だけに押したくなったら、押す向きを決める値を足す。
