# 描画の流れ（HDR・PBR・空の映り込み・光・AO）

ECS のゲームの物の描き方。空とレイトレの影は `docs/design/sky_and_shadows.md`。
旧 API のゲーム（Convoy・ThrustLimit）は今までの Object3d（Phong）のままで、見た目は変わらない。

## 1フレームの流れ
```
① ゲームの絵（HDR）     game->Draw()   RenderSystem: 空 → 影の木（全部）→ 物（PBR。Game ビューは視錐台の中だけ）   ＋ デバッグの線
② 画面の絵             HdrPostProcess: ブルーム → [ブラー・色収差 → 露出 → 色の調整 → トーンマップ → ビネット・フラッシュ → sRGB → 粒]（[] は1パス）
③ 画面の 2D            game->DrawUI()  UISystem（UI）・場面の切り替えの絵
④ スワップチェーンへ   （Debug では ImGui を重ねる）
```
- 描画先は `SceneRenderTargets`（`docs/design/graphics.md` の 8）。① は `BeginScene` 〜 `EndScene`、②③ は `BeginFinal` 〜 `EndFinal`（仕上げた絵）、④ はデバイスの `PreDraw` 〜 `PostDraw`。
- ① のゲームの絵は `R16G16B16A16_FLOAT`（`kSceneColorFormat`。`Graphics/RenderFormats.h`）。1 を超える明るさを持てる。
- 明るさを丸めるのは ② の1か所だけ。空も物も線形の明るさのまま描く（物ごとに丸めると、明るさの基準がそろわない）。
- UI は ③ でトーンマップの後の絵に描く。トーンマップが UI の色に掛からないように。**2D を描くシステムは `ISystem::DrawUI` に書く**（`Draw` に書くとトーンマップされる）。

### PSO は描画先の形式ごと
同じパイプラインを HDR の絵にも画面の絵にも描けるよう、`GraphicsPipeline` は今の描画先の形式（`GraphicsDevice::GetRenderTargetFormat`）を見て PSO を選ぶ（「名前 × ブレンド × 形式」）。
自分で描画先を設定したら `SetRenderTargetFormat` で知らせる。`pipelines.json` には形式を書かない。

## 仕上げ（`PostProcess` 部品・`Graphics/HdrPostProcess`）
| キー | 既定 | 中身 |
|---|---|---|
| `exposure` | 1 | 丸める前に掛ける明るさ |
| `tonemap` | `"aces"` | `"aces"`（映画の色の決まりを近い式にした物）/ `"reinhard"` / `"none"`（1 を超えた所を切る） |
| `bloom` | `{ intensity 0.15, threshold 1, radius 1 }` | にじみ。`threshold` より明るい所がにじむ |
| `colorGrading` | `{ saturation 1, contrast 1, temperature 0, tint 0, filterColor 白 }` | 色の調整。トーンマップの前（線形の HDR）に掛ける |
| `vignette` | `{ intensity 0, smoothness 0.5, color 黒 }` | 画面の端を color に寄せる |
| `chromaticAberration` | `{ intensity 0 }` | 端ほど赤を外・青を内へずらして読む（1 で四隅が幅の約 2%） |
| `radialBlur` | `{ intensity 0, center [0.5, 0.5] }` | 中心へ向かって中心までの距離 × intensity を 16 点で平均 |
| `grain` | `{ intensity 0, size 1.5 }` | フィルムの粒。sRGB に直した後に足す |
| `flash` | `{ intensity 0, color 白 }` | 画面を color で覆う。トーンマップの後に重ねる |

画面の効果は **効果ごとのまとまり（JSON の object）で、強さ 0 で切れる**（オン・オフの真偽を別に持たない。値が1つ減り、演出で強さを足すだけで入る）。色は sRGB で書き、`RenderSystem::Draw` が線形に直して `HdrSettings` に渡す。
旧い平らなキー（`bloom: true/false`・`bloomThreshold`・`bloomIntensity`・`bloomRadius`）も読む。保存は新しい形。

- 自分の描画先を同じ決まりで仕上げたいときは、`HdrPostProcess` を別に作って `ResolveTo`（ブルームの縮小した絵は持ち主ごと。エフェクトエディタのプレビュー）。
- 部品が無くても、ECS の絵は既定の値で仕上げる（線形の HDR で描いているので、丸めないと白く飛ぶ）。
- `RenderSystem::Draw` が毎フレーム `HdrPostProcess::SetFrameSettings` で渡す。**受け取らなかったフレームは素通し**（丸めない・sRGB に直さない・にじまない）。旧 API のゲームの見た目はこれで変わらない。
- ブルーム: 明るい所を半分の大きさに取り出し（13 点の縮小。最初の段だけ明るい所を取り出す）、さらに半分ずつ6段まで縮めてから、小さいほうから拡大して足し戻す。縮めるほど広くにじむので、近くは鋭く遠くは柔らかい光になる。

### 画面の効果は、トーンマップと同じ1パス（`Tonemap.PS.hlsl`）
今ある効果はどれも「その画素の色と、近くの数点」で決まるので、パスを増やさずトーンマップのシェーダの中で掛ける（中間の絵も要らない。効果を足しても GPU の手間はほぼ読む点の数だけ）。順番に意味がある:
1. **読む**: ラジアルブラー（中心へ 16 点）× 色収差（赤と青をずらして3回）。ブルームも同じ位置で読む（ブラーがにじみにも掛かる）。16 点だと複製が段になって見えるので、読み始めを画素ごとに乱れた値でずらして細かい粒に変える。
2. 露出。
3. **色の調整**（線形の HDR）: 色温度・色味・フィルタを C++ で 3x3 の行列1つにまとめて掛ける → コントラスト（中間の灰 0.18 を中心に、明るさの比で広げる。HDR の明るい所も壊れない）→ 彩度。トーンマップの前に掛けるのは、光の量のまま扱えて、丸めた後の色が飽和で潰れないから（Unity の HDR のグレーディングと同じ考え方）。
   - 色温度と色味は Unity の White Balance と同じ式（白の基準 D65 を黄〜青の線と緑〜赤紫へずらし、目の錐体の応答 LMS の空間で割る）。どちらも 0 のときは行列の行き来の誤差も入れない（フィルタだけの対角の行列）。
4. トーンマップ。
5. **ビネット・フラッシュ**: 0〜1 になった絵に重ねる（フラッシュの白がちゃんと白になる・ビネットの黒がトーンマップで持ち上がらない）。ビネットは縦横比を掛けて丸く暗くする。
6. sRGB。
7. **粒**: 人の目に等間隔な sRGB で足す（暗い所ほど目立ち、明るい所では弱める）。模様は実時間の刻みで変える（ヒットストップの間もざらざら動く）。

効果の既定は全部「何もしない」なので、旧 API のゲームとエフェクトエディタのプレビューの見た目は変わらない。
深度や前のフレームの絵が要る効果（被写界深度・モーションブラー・TAA・SSAO など）は、この1パスには入らない（深度を読める形への作り替え・速度の絵・履歴の絵が要る）。まだ作っていない。

### 演出の上乗せ（`World::PostEffectKicks`・C# の `PostEffects`）
- 部品の値は普段の見た目。演出（必殺技のブラー・被弾の赤）で一瞬だけ足すのは `PostKicks`（World に1つ）。**部品の値は書き換えない**ので、再生を止めればシーンは元のまま、C# が「戻す」を書かなくてよい。
- 足した強さは **ゲームの時間** で消える（`RenderSystem::Update` がゲームを進めている間だけ `Advance(DeltaTime)`）。スローなら遅く消え、**ヒットストップの間は止まったまま残る**（止まった瞬間にブラーが張り付く見え方）。
- 消え方は strength × (1 − 経った / 秒)²（始めが強く、すぐ弱まる）。同じ効果を重ねたら、足さずにいちばん強い物（連打で白く飛ばない）。
- 上乗せできるのは `radialBlur`・`chromaticAberration`・`vignette`・`grain`・`flash`（強さ1つで意味が通る物だけ。色の調整は「場面の雰囲気」で、演出で一瞬足す物ではないので外した）。flash は色も持ち、部品の色と強さの割合で混ぜる。
- `World::Clear`（シーンの読み直し・再生の停止・C# の入れ替え）で消える。見た目だけの値で、C# からは読めない（挙動の根拠にさせない）。
- 窓口: `post.kick`（足す）・`post.state`（今の強さ）。台本は `post_effects`。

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

## 描き方を選ぶ（MeshRenderer の `shading`。2026-11-14 にユーザーと決めた）
- `pbr`（既定）・`toon`（セル。段の陰影・影の色・縁の光）・`phong`（Lambert ＋ Blinn-Phong）・`unlit`（光を受けない）。トゥーンと Phong の値は `Material`（付けていなければ部品の既定値）。
- 描き方ごとに別のシェーダ（`Toon.PS.hlsl`・`Phong.PS.hlsl`・`Unlit.PS.hlsl`）とパイプライン（`Toon` / `ToonRT` …）。**ルートパラメータの並びは4つとも Pbr と同じ**なので、RenderSystem はパイプラインの名前を替えるだけ（影の木があり、`...RT` の版が作れていればそれ）。
- 共通の構造体・レジスタ・下ごしらえ（色と法線を読む・点光源の弱まり・環境光・遮蔽・自分で光る色）は `Lighting.hlsli`。Pbr は構造体と小さい関数だけを使い、計算は自分で持つ。
- 材質の定数（`PbrMaterial`、144 バイト）は4つで共有し、後ろにトゥーンと Phong の値（影の色・縁の光・段の数・ぼかし・鋭さ・強さ）と網点・斜線の値。Pbr は後ろを読まない。
- 並べ替えのキーのパイプラインの部分は「モデルの種類 × 描き方 × 合成」。同じ描き方が続いて並び、設定し直しは描き方が変わる所だけ（`render.stats` の `pipelineBinds`）。
- 名前の表は `Components.h` の `kShadingNames` 1つ（`Systems.cpp` の `kShadingPipelines` と同じ順。数は `static_assert` で縛る）。知らない名前は問題として出し、pbr で描く。
- トゥーンの段は `ToonRamp`（明るさ × 段の数 ＋ 0.5 を切り捨てて、いちばん近い段へ。境目だけ `toonSmoothness` の幅でなめらかに）。環境光は向きで変わると段がぼやけるので、上と下の平均の一色。
- Phong の拡散は `色 × NdotL × 光`。強さ 1 の白い光で白い面の明るさが PBR と同じになる（描き方を替えても明るさが大きく変わらない）。
- 旧 API の `Object3d.PS.hlsl` の Lambert / Half Lambert / Blinn-Phong とは別物（あちらは旧 API のゲームと布だけが使う）。
- 輪郭線と網点・ハッチングは次の節。

## 輪郭線と網点・ハッチング（2026-11-14 にユーザーと決めた）
- **輪郭線**（どの描き方でも。`Material.outlineWidth` が 0 なら無し）: インバーテッドハル。パイプライン `Outline`（`Outline.VS.hlsl` / `Outline.PS.hlsl`。`"cull": "front"`）で、頂点を外へ `outlineWidth` メートル押し出して裏だけを描く。不透明を描き終えて半透明の前に1回まとめて描く（物ごとに切り替えると設定し直しが増える。最初の半透明に当たった所で、`visible` の判定より前に呼ぶ。半透明が無ければループの後）。描いた後は `boundPipeline` を戻し、次の物にパイプラインを設定し直させる。
- 角の尖った形は `outlineFromCenter`（物の中心から外へ押す。`engine:cube` は面ごとに法線が別なので、法線で押すと角で切れる）。凸な形向け。
- 内側の角の線（立方体の手前の縦の辺など）は出ない。画面から線を引く方式は、法線を絵に書き出す仕組みが要るので後回し。
- **網点・ハッチング**（toon だけ）: 段ごとに `toonBandFills`（solid / halftone / hatch。暗い段から。足りない段は solid）。模様は画面の位置で決め（画面に貼り付く。物を動かすと模様の上を物が滑って見える）、大きさは画面の高さ 1080 の画素（`SceneLighting.viewportHeight`。窓の大きさを変えても見た目の大きさがそろう）。
- 模様の線は1つ暗い段の色、いちばん暗い段は `toonInkColor`。模様は太陽の陰影にだけ掛け、点光源・環境光・縁の光は今までどおり。
- 塗り方は 2 ビットずつ `uint` 1つに詰めて送る（名前の表は `Components.h` の `kBandFillNames`。並びが番号で、`Toon.PS.hlsl` の `kFill*` と同じ）。
- 輪郭線の値は材質とは別の `OutlineConstants`（32 バイト）。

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

## 霧（`Fog` 部品。2026-11-16 にユーザーと決めた）
遠いほど・低い所ほど濃くなる霧。値はシーンの最初の `Fog`（`density`・`heightFalloff`・`baseHeight`・`startDistance`・`maxOpacity`・`color`・`intensity`・`fromSky`）。
- **物のシェーダの最後で掛ける**（`Lighting.hlsli` の `ApplyFog`。Pbr / Toon / Phong / Unlit）。後処理にしないのは、深度のバッファを読める形に作り替える要があり、半透明の物に後ろの物の距離で霧が掛かるため。
- 値は `SceneLighting`（b3）の後ろ。ルートパラメータは変えていない。`density` 0 で `fogMode` 0（シェーダはすぐ戻る）。
- 濃さは `density × exp(-heightFalloff × (h - baseHeight))`。光線に沿った平均の濃さを式1つで出し（指数の積分）、見えなくなる割合は `1 - exp(-通った量)`（Beer–Lambert）。UE の Exponential Height Fog と同じ考え方。`heightFalloff` 0 で距離だけの霧。
- `fromSky`: カメラから点への向きで焼いた空（環境の立方体の絵の 1 の段）を読む。遠くの物が後ろの空に溶ける。Sky が無ければ太陽の部品の空・地面の2色。
- 掛からない物: 空そのもの・エフェクト・輪郭線・旧 API のモデル。足すときは、それぞれのシェーダで同じ関数を呼ぶ（輪郭線は b3 をルートパラメータに足す）。
- 足し算で描く半透明（`blend: add`）も霧の色に寄る（シェーダは合成のしかたを知らない）。気になったら、足し算の物は霧を「消える」方向に掛ける版を作る。

## 気をつけること
- **C++ と HLSL で並びをそろえる構造体**: `SkyShaderParams`（`Graphics/SkyEnvironment.h`）、`PbrMaterialConstants` / `SceneLighting`（80 バイト。2026-11-16 まで HLSL だけ `pad` が残っていて `viewportHeight` がずれていた）/ `LocalLight`（`ECS/Systems.cpp` と `shaders/Lighting.hlsli`）、`OutlineConstants`（`ECS/Systems.cpp` と `Outline.VS.hlsl` / `Outline.PS.hlsl`）。大きさは `static_assert` で縛ってある。
- **`Pbr` / `Toon` / `Phong` / `Unlit`（と `...RT`）のルートパラメータの番号は4つとも同じにし、 `RenderSystem::Draw` の `SetGraphicsRoot*` と一致させる**（材質 0・行列 1・カメラ 2・太陽 3・テクスチャ 4〜8・環境 9・光の設定 10・光の並び 11・TLAS 12）。
- `engine:sphere`（直径1の UV 球）を足した。材質の見え方を確かめるのに使う。
- 旧 API の Object3d は HDR の絵に描いても、素通しの仕上げで今までと同じ見た目になる（線形にも直していない）。
