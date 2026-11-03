# 8. プレハブ

（2026-11-03 時点）

プレハブは**エンティティのひな形**（親子ごと）。`resources/prefabs/<名前>.json` に置き、シーンに置いたり、C# から出したりする。

## 作る
- **エディタ**: Hierarchy のエンティティを Assets へドラッグ（か右クリック → プレハブとして書き出す）。子ごと書き出し、置いてあった物はそのプレハブにつながる。
- **手で書く**: シーンの `"entities"` と同じ形。**最初の1つが親**。
```json
{ "entities": [
    { "name": "Shot", "components": { "Transform": { "scale": [0.25, 0.25, 0.25] }, "Collider": { "shape": "sphere", "radius": 0.6 }, "Shot": { "speed": 36.0 } } },
    { "name": "Glow", "components": { "Transform": { "parent": "Shot" }, "MeshRenderer": { "blend": "add" } } }
] }
```
- 直すのも今は JSON を手で（エディタでプレハブを開いて直す仕組みはまだ無い）。直すと、置いた物全部に効く（シーンを読み直したとき）。

## シーンに置く
- Assets のプレハブを**ダブルクリック**か Hierarchy へ**ドラッグ**。
- シーンにはプレハブと**違う所だけ**が保存される（`"prefab": "Coin"` と、変えた値だけ）。

## C# から出す・消す
```csharp
Entity? shot = World.Instantiate("Shot", t.Position + t.Forward * 0.8f, t.Rotation);
if (shot is null) { Debug.LogError("Shot が無い"); }
shot?.Destroy();
```
- 出すのはすぐ（その更新から当たり・描画に入る。Behaviour の Update は次の更新から）。消すのは更新の最後（子ごと）。
- 出すたびに名前が付け直される（`Shot`・`Shot#2`…）。
- **何を出すかは名前で受け取る**（`public string prefab = "Shot";`）。中身はプレハブの JSON に置く。

## 例（Sandbox）
`Coin`（拾える物）・`Shot`（弾。尾のエフェクト付き）・`Door`（触れるとシーンを移る）

## くわしく
`docs/design/prefab.md`
