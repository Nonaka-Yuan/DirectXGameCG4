# 11. 見た目

（2026-11-10 時点）

## 物の見た目
| 部品 | 中身 |
|---|---|
| `MeshRenderer` | モデル（`engine:cube`・`engine:sphere`、ゲームの `resources/名前/名前.glb`）・色・合成（normal / add…） |
| `Material` | 金属っぽさ・ざらつき・発光の色と強さ。付けなければモデルのファイル（glTF）の値 |
| `Animation` | モデルの中のアニメーションを流す（[アニメーション](17_animation.md)）（クリップ・速さ・繰り返す）。見た目だけ（長さを挙動の根拠にしない） |
- 自分で光る物は、発光の強さを 1 より大きく（ブルームでにじむ）。

## 光と空
| 部品 | 中身 |
|---|---|
| `DirectionalLight` | 太陽。向き・強さ・色・影（レイトレ。DXR 1.1 の GPU だけ）・影のぼけ |
| `PointLight` / `SpotLight` | 電球・スポットライト（場所は Transform、スポットは Transform の前向き） |
| `Sky` | 空（大気の散乱か3色のグラデーション）・太陽・雲。空からの環境光と映り込みも作る |
| `AmbientOcclusion` | 物の影で暗くなる所（レイトレ。重い） |
| `PostProcess` | 仕上げ: 露出・トーンマップ・ブルーム |
- 新しいシーンの基本の形に、光・空・カメラが入っている。

## カメラ
`Camera` 部品（視野角・近い面・遠い面・使う）。場所と向きは Transform。追いかけるカメラは、プレイヤーの子にするか、C# で Transform を動かす。
- **カメラに映らない物は描かない**（視錐台カリング。Game ビューではいつも。設定は無い）。物をたくさん置いても、画面の外の物は描く手間がかからない。影は画面の外の物からも落ちる。
- Debug ビュー（Tab）では全部描く。いくつ描いて・いくつ外したかは窓口の `render.stats`（`drawn` / `culled`）。

## くわしく
`docs/design/rendering.md`・`docs/design/sky_and_shadows.md`
