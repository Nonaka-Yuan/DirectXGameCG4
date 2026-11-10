# 描画の流れ（HDR・PBR・空の映り込み・光・AO）

ECS のゲームの物の描き方。空とレイトレの影は `docs/design/sky_and_shadows.md`。
旧 API のゲーム（Convoy・ThrustLimit）は今までの Object3d（Phong）のままで、見た目は変わらない。

## 1フレームの流れ
```
① ゲームの絵（HDR）     game->Draw()   RenderSystem: 空 → 影の木（全部）→ 物（PBR。Game ビューは視錐台の中だけ）   ＋ デバッグの線
② 画面の絵             HdrPostProcess: ブルーム → 露出 → トーンマップ → sRGB
③ 画面の 2D            game->DrawUI()  UISystem（UI）・場面の切り替えの絵
④ スワップチェーンへ   （Debug では ImGui を重ねる）
```
- ① のゲームの絵は `R16G16B16A16_FLOAT`（`DirectXCommon::kSceneColorFormat`）。1 を超える明るさを持てる。
- 明るさを丸めるのは ② の1か所だけ。空も物も線形の明るさのまま描く（物ごとに丸めると、明るさの基準がそろわない）。
- UI は ③ でトーンマップの後の絵に描く。トーンマップが UI の色に掛からないように。**2D を描くシステムは `ISystem::DrawUI` に書く**（`Draw` に書くとトーンマップされる）。

### PSO は描画先の形式ごと
同じパイプラインを HDR の絵にも画面の絵にも描けるよう、`GraphicsPipeline` は今の描画先の形式（`DirectXCommon::GetRenderTargetFormat`）を見て PSO を選ぶ（「名前 × ブレンド × 形式」）。
自分で描画先を設定したら `SetRenderTargetFormat` で知らせる。`pipelines.json` には形式を書かない。

## 仕上げ（`PostProcess` 部品・`Graphics/HdrPostProcess`）
| キー | 既定 | 中身 |
|---|---|---|
| `exposure` | 1 | 丸める前に掛ける明るさ |
| `tonemap` | `"aces"` | `"aces"`（映画の色の決まりを近い式にした物）/ `"reinhard"` / `"none"`（1 を超えた所を切る） |
| `bloom` / `bloomThreshold` / `bloomIntensity` / `bloomRadius` | true / 1 / 0.15 / 1 | にじみ。`bloomThreshold` より明るい所がにじむ |

- 自分の描画先を同じ決まりで仕上げたいときは、`HdrPostProcess` を別に作って `ResolveTo`（ブルームの縮小した絵は持ち主ごと。エフェクトエディタのプレビュー）。
- 部品が無くても、ECS の絵は既定の値で仕上げる（線形の HDR で描いているので、丸めないと白く飛ぶ）。
- `RenderSystem::Draw` が毎フレーム `HdrPostProcess::SetFrameSettings` で渡す。**受け取らなかったフレームは素通し**（丸めない・sRGB に直さない・にじまない）。旧 API のゲームの見た目はこれで変わらない。
- ブルーム: 明るい所を半分の大きさに取り出し（13 点の縮小。最初の段だけ明るい所を取り出す）、さらに半分ずつ6段まで縮めてから、小さいほうから拡大して足し戻す。縮めるほど広くにじむので、近くは鋭く遠くは柔らかい光になる。

## PBR（`Material` 部品・パイプライン `Pbr` / `PbrRT`・`Pbr.PS.hlsl`）
glTF と同じ「金属っぽさ・ざらつき」方式。
| キー | 既定 | 中身 |
|---|---|---|
| `metallic` | 0 | 0 = 金属でない（プラスチック・木・石）、1 = 金属。間はふつう使わない |
| `roughness` | 0.5 | 0 = つるつる（くっきり映り込む）、1 = ざらざら |
| `emissive` / `emissiveIntensity` | 黒 / 1 | 自分で光る色（sRGB）。強さを 1 より大きくするとブルームでにじむ |

- **`Material` を付けなければ、モデルのファイル（glTF）の値で描く。** OBJ のように値が無い物は metallic 0・roughness 0.5。付けると全部のサブメッシュをこの値で描く。色は MeshRenderer の `color`（ファイルの色に掛ける）。
- glTF から読む物（`ModelLoader.cpp` の `ReadPbrMaterial`）: 色・金属っぽさ・ざらつき・自分で光る色と、テクスチャ（色・金属っぽさ/ざらつき・法線・自分で光る色・遮蔽）。
- 光の計算: 直接光は Cook-Torrance（GGX・Smith・Schlick）、拡散は Lambert（金属は拡散しない）。
- 法線マップ: 頂点に接線が無いので、画面上の位置と UV の変わり方から接線を作る（cotangent frame）。
- 色のテクスチャ・JSON の色は sRGB で書いてあるので、シェーダで線形に直してから使う。

### ECS は Model の描く関数を使わない
`RenderSystem` が `Pbr` のパイプラインと定数を自分で設定し、Model からは形（頂点・インデックス・サブメッシュ・テクスチャ）だけを借りる（`Model::BindGeometry` / `ForEachVisibleSubMesh`）。
Model の描く関数は旧 API のゲームの Phong のまま残すため。布だけは形を描く直前に作るので、今までの Object3d で描く。

## 空の映り込みと環境光（IBL・`Graphics/SkyEnvironment`）
1. 空を 64×64 の立方体の絵に焼く（太陽の円盤は描かない。太陽は直接光で足すので）。
2. 6段（64 → 2）に、段ごとにざらつきを上げて GGX のばらつきどおりにぼかす（パイプライン `EnvPrefilter`）。
3. 物は、ざらつきに合わせた段を反射の向きで読み（映り込み）、いちばんぼかした段を法線の向きで読む（拡散の環境光）。
- 映り込みの強さ（フレネルと陰りの平均）は表（LUT）を使わず、近い式（Karis のモバイル向け）で出す。
- **空の値が変わったときだけ焼き直す。** 雲が流れるだけでは焼き直さない（映り込みの雲は止まって見える）。
- Sky が無いシーンは、光の部品の空・地面の2色（`ambientSky` / `ambientGround`）で環境光を出す。
- 強さは Sky の `ambientIntensity`。

## 点光源・スポットライト（`PointLight` / `SpotLight` 部品）
| 部品 | キー |
|---|---|
| `PointLight` | `color`（sRGB）・`intensity`・`range`・`shadows` |
| `SpotLight` | 上に加えて `angle`（円すいの半分の開き・度）・`innerAngle`（ここまで同じ明るさ） |
- 位置は Transform、スポットライトの向きは Transform の前（ローカルの +Z）。
- 明るさは距離の2乗で弱まり、`range` の手前でなめらかに 0（UE と同じ形）。
- 全部を1つの並び（StructuredBuffer）にしてシェーダへ渡し、画面の点ごとに全部を足す（数の上限なし。多いと重い）。
- `shadows` は光の所まで光線を飛ばすレイトレの影（DXR 1.1 が使えなければ影なし）。

## 視錐台カリング（2026-11-10）
**Game ビューでは、いつもカメラの視錐台の外の物を描かない。** 入り切りの設定は持たない（ゲームの絵は Game ビューで決まり、カリングで見た目は変わらないので、切る理由が無い）。
- **判定**: モデルを囲む箱（読んだときの頂点から作る。`RenderSystem::GetLocalBounds`）の 8 つの角を「ワールド × ビュー × 射影」で同次座標へ送り、6 つの面のどれか1つで 8 つとも外なら描かない（`OutsideFrustum`）。同次座標のまま比べるので、カメラの後ろの角が混ざっても正しい。面の角をまたいで外にある物は残ることがある（描きすぎるだけ）。
- **骨で動く物**は手足が読んだときの箱からはみ出すので、箱をいちばん長い辺の半分ずつ広げる。**布**（頂点を毎フレーム動かす）と**箱が作れない物**はいつも描く。
- **Debug ビューはカリングしない。** 自由なカメラでどこから見ても全部描き、描いた数が「シーンの全部」になる（Game ビューと見比べられる）。
- **影の木（BLAS / TLAS）には画面の外の物も入れる。** 影・AO・点光源の影は画面の外の物からも落ちるため（カメラの上にある物の影が床に落ちる）。木に入れる物だけ `PrepareDraw`（行列・スキニング）をする。影が無いシーンでは画面の外の物の準備は飛ばす。骨の姿勢はアニメーションを進めたとき（Update）に出来ているので、`BoneAttachment` は画面の外でも付いていく。
- 映り込みは空を焼いた絵だけで物を映さないので、カリングは効かない。エフェクトは別の描き方（`Effects` システム）で、このカリングは掛からない。
- 窓口の `render.stats` の `culled` が外した数（`drawn` は描いた数）。台本は `resources/tests/frustum_cull.json`。

## AO（`AmbientOcclusion` 部品・レイトレ）
物の影になって暗くなる所。`radius`（光線の長さ・既定 1）、`samples`（本数・既定 8）、`strength`（0〜1）。
- 法線のまわりへ短い光線を飛ばし、物に当たった割合だけ**環境光だけ**を暗くする（太陽や電球の光は影で決まるので暗くしない）。
- 本数が少ないと粒が見える（ぼかしや前のフレームとの平均はまだしていない）。
- DXR 1.1 が使えないと何もしない。
- **WARP（CI）ではとても重い。** Sandbox のシーンには入れていない（入れると `-warp -test` が約4分 → 約10分になった。2026-11-01）。

## 気をつけること
- **C++ と HLSL で並びをそろえる構造体**: `SkyShaderParams`（`Graphics/SkyEnvironment.h`）、`PbrMaterialConstants` / `SceneLighting` / `LocalLight`（`ECS/Systems.cpp`）。大きさは `static_assert` で縛ってある。
- **`Pbr` / `PbrRT` のルートパラメータの番号は `RenderSystem::Draw` の `SetGraphicsRoot*` と一致させる**（材質 0・行列 1・カメラ 2・太陽 3・テクスチャ 4〜8・環境 9・光の設定 10・光の並び 11・TLAS 12）。
- `engine:sphere`（直径1の UV 球）を足した。材質の見え方を確かめるのに使う。
- 旧 API の Object3d は HDR の絵に描いても、素通しの仕上げで今までと同じ見た目になる（線形にも直していない）。
