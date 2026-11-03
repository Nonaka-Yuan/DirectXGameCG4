# 7. 当たり判定

（2026-11-03 時点）

## Collider を付ける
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

## 形を見る
Hierarchy の **当たり判定** にチェックで、形が線で出る（シーンの `"systems"` に `ColliderGizmo` が要る）。赤 = 触れている、緑 = 押し離す、水色 = 当たりだけ。

## 例（Sandbox）
- 壁 `Wall`（aabb・solid・動かない）、プレイヤー `Box`（obb・solid・当たる相手 Wall, Crate, Coin）、弾 `Shot`（sphere・sweep・当たる相手 Coin, Wall, Crate）。

## くわしく
`docs/design/collision.md`
