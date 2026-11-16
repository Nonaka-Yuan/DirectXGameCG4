# 11. 見た目

（2026-11-16 時点）

## 物の見た目
| 部品 | 中身 |
|---|---|
| `MeshRenderer` | モデル（`engine:cube`・`engine:sphere`、ゲームの `resources/名前/名前.glb`）・色・合成（normal / add…）・描き方（`shading`: pbr / toon / phong / unlit） |
| `Material` | 金属っぽさ・ざらつき・発光の色と強さ（pbr）、段の数・影の色・縁の光（toon）、ハイライトの鋭さと強さ（phong）。付けなければモデルのファイル（glTF）の値と既定値 |
| `Animation` | モデルの中のアニメーションを流す（[アニメーション](17_animation.md)）（クリップ・速さ・繰り返す）。見た目だけ（長さを挙動の根拠にしない） |
- 自分で光る物は、発光の強さを 1 より大きく（ブルームでにじむ）。
- 描き方（`shading`）: `pbr` は金属っぽさ・ざらつきの写実的な見た目、`toon` はアニメ調（明るさが段になり、影の色を選べ、輪郭が光る）、`phong` は昔ながらのハイライト、`unlit` は光を受けず色そのまま（看板・光る物）。
  ```json
  "MeshRenderer": { "model": "engine:sphere", "color": [ 1, 0.6, 0.4, 1 ], "shading": "toon" },
  "Material": { "toonSteps": 2, "toonShadowColor": [ 0.55, 0.55, 0.7 ], "rimIntensity": 0.5 }
  ```
- 輪郭線と網点（アニメ・マンガ風）: Material の `outlineWidth`（メートル。0 で無し。角の尖った形は `outlineFromCenter: true`）で輪郭線（どの描き方でも）。toon なら `toonBandFills` で段ごとに網点（halftone）・斜線（hatch）。並びは暗い段から。模様は画面に貼り付く。
  ```json
  "Material": { "toonSteps": 2, "toonBandFills": [ "hatch", "halftone", "solid" ], "outlineWidth": 0.03, "outlineFromCenter": true }
  ```

## 光と空
| 部品 | 中身 |
|---|---|
| `DirectionalLight` | 太陽。向き・強さ・色・影（レイトレ。DXR 1.1 の GPU だけ）・影のぼけ |
| `PointLight` / `SpotLight` | 電球・スポットライト（場所は Transform、スポットは Transform の前向き） |
| `Sky` | 空（大気の散乱か3色のグラデーション）・太陽・雲。空からの環境光と映り込みも作る |
| `AmbientOcclusion` | 物の影で暗くなる所（レイトレ。重い） |
| `Fog` | 霧。遠いほど・低い所ほど濃い。色は決めた色か空の色（`fromSky`）。濃さ 0 で無し |
| `PostProcess` | 仕上げ: 露出・トーンマップ・ブルームと画面の効果（下の「画面の仕上げ」） |
- 新しいシーンの基本の形に、光・空・カメラが入っている。
- 霧: 空の部品と同じく、空のエンティティに `Fog` を1つ付ける。遠くの物を空に溶かすなら `fromSky: true`、足元に溜まる霧なら `heightFalloff` を大きく（0.5〜1）。
  ```json
  "Fog": { "density": 0.03, "heightFalloff": 0.3, "startDistance": 5, "fromSky": true }
  ```

## 画面の仕上げ（ポストエフェクト）
画面全体に掛ける効果は `PostProcess` 部品に書く（シーンに1つ。空のエンティティに付ける）。効果ごとにまとまっていて、**強さ（`intensity`）0 で切れる**。色は sRGB で書く。
```json
"PostProcess": {
  "exposure": 1, "tonemap": "aces",
  "bloom": { "intensity": 0.15, "threshold": 1, "radius": 1 },
  "colorGrading": { "saturation": 1.2, "contrast": 1.1, "temperature": 0.3, "tint": 0, "filterColor": [ 1, 1, 1 ] },
  "vignette": { "intensity": 0.4, "smoothness": 0.5, "color": [ 0, 0, 0 ] },
  "chromaticAberration": { "intensity": 0.3 },
  "radialBlur": { "intensity": 0, "center": [ 0.5, 0.5 ] },
  "grain": { "intensity": 0.2, "size": 1.5 },
  "flash": { "intensity": 0, "color": [ 1, 1, 1 ] }
}
```
| 効果 | 何に使う | 値 |
|---|---|---|
| `bloom` | 明るい所がにじむ（発光・炎） | `threshold` より明るい所がにじむ |
| `colorGrading` | 場面の色の雰囲気（夕方は暖かく、夜は青く、ピンチは色を抜く） | 彩度（0 で白黒）・コントラスト・色温度（−1 青〜+1 黄）・色味（−1 緑〜+1 赤紫）・フィルタの色 |
| `vignette` | 画面の端を暗くして目を真ん中へ。赤くすれば被弾・瀕死 | `smoothness` が大きいほど広くなめらか |
| `chromaticAberration` | 端の色ずれ。衝撃・カメラっぽさ | 0.2〜0.5 くらい |
| `radialBlur` | 中心へ流れるぼかし（必殺技・加速・ダッシュ） | 中心までの距離に対する割合（0.2 で 2 割） |
| `grain` | フィルムのざらつき | 0.2〜0.4 くらい |
| `flash` | 画面を色で覆う（白い閃光・赤い被弾・暗転） | 1 で全部その色 |
- Inspector の PostProcess にも同じまとまりで出る。触るとすぐ絵が変わる。
- 前の書き方（`"bloom": true` と `bloomThreshold` など）も読める。保存すると新しい形になる。

### 演出で一瞬だけ足す（C#）
必殺技のブラーや被弾のフラッシュは、部品を書き換えずに **上乗せ** する。足した強さはゲームの時間で消えていく（始めが強く、すぐ弱まる）。
```csharp
PostEffects.Kick("radialBlur", 0.3f, Time.Frames(24));     // 24 フレームで消える
PostEffects.Kick("chromaticAberration", 0.8f, 0.2f);
PostEffects.Flash(new Vector3(1, 0.1f, 0.1f), 0.6f, 0.25f); // 赤いフラッシュ
```
- 名前は部品のキーと同じ（`radialBlur`・`chromaticAberration`・`vignette`・`grain`・`flash`）。強さの意味も部品の `intensity` と同じで、部品の値に足される。
- **ヒットストップの間は消えずに残る**（止まった瞬間にブラーが張り付く）。スローなら遅く消える。
- 同じ効果を重ねると、足さずにいちばん強い物が出る（連打しても白く飛ばない）。
- 再生を止める・シーンを替えると消える。部品の値は変わらない。
- 窓口からも試せる: `post.kick {"effect":"radialBlur","strength":0.3,"seconds":1}`・今の強さは `post.state`。

## カメラ
`Camera` 部品（視野角・近い面・遠い面・使う）。場所と向きは Transform。追いかけるカメラは、プレイヤーの子にするか、C# で Transform を動かす。
- **カメラに映らない物は描かない**（視錐台カリング。Game ビューではいつも。設定は無い）。物をたくさん置いても、画面の外の物は描く手間がかからない。影は画面の外の物からも落ちる。
- Debug ビュー（Tab）では全部描く。いくつ描いて・いくつ外したかは窓口の `render.stats`（`drawn` / `culled`）。

## くわしく
`docs/design/rendering.md`・`docs/design/sky_and_shadows.md`
