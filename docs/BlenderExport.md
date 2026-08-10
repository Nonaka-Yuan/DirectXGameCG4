# Blender からのモデル・アニメーション書き出し手順

EwanEngine が読み込める形で機体を書き出すための条件をまとめたものです。
記載はすべて実際のエンジンコードの挙動に基づいています。仕様を変えたらこの文書も直してください。

---

## 1. ファイル配置

`Model::CreateFromGLTF(modelName)` は `resources/<modelName>/<modelName>.gltf` を探し、
無ければ `.glb` にフォールバックします（`EwanEngine/3D/Model.cpp`）。

**フォルダ名とファイル名（拡張子を除く）を一致させてください。**

```
resources/OO_run/OO_run.glb   ← メッシュもアニメーションも全部ここ
resources/OO_run/float.png    ← 外部テクスチャを使う場合のみ
```

`Character::Initialize` はメッシュと同じファイルからアニメーションを読みます。
**1機体1ファイルにまとめるのが正道**です。

---

## 2. 出力形式

**glTF Binary (`.glb`)** を選んでください。テクスチャ埋め込みが効きます。
`.gltf` + 外部PNG でも動きますが、ファイルが散らばるだけで利点がありません。

**Transform → `+Y Up` は ON のまま**（既定）。エンジンはこの前提で座標変換しています。

---

## 3. 向きとスケール

> ここが一番事故ります。

### 左右の反転

エンジンは読み込み時に **X座標を反転**して右手系→左手系に変換します。
頂点・法線・ボーン・アニメーションのキー全てに一貫してかかり、
面の巻き順も `aiProcess_FlipWindingOrder` で合わせているので **見た目は正しく出ます**。

ただし **左右が入れ替わります**。右手に武器を持たせたつもりが左手になります。
非対称なモデルを作るときは、ゲーム内で意図した側になっているか必ず確認してください。

### 正面の向き

`Character::kModelYawOffset = 0` なので、エンジンは **+Z が正面**の前提です。
理屈上は Blender で **-Y を正面**にすれば合いますが、
**確実なのは既存の `OO_run.glb` を Blender にインポートして、その向きに合わせること**です。

### 寸法

同じ理由で、寸法も既存モデルに合わせてください。コード側の前提は以下の通りです。

| 項目 | 値 | 定義場所 |
|---|---|---|
| 地面の高さ | `0` | `Locomotion::Parameters::groundY` |
| 機体中心の高さ | `5.0` | `Character::kCenterHeight` |
| 当たり判定の半径 | `3.0` | `Character::kHitRadius` |
| 地上移動速度 | `0.30 / フレーム`（= 18/秒） | `Locomotion::Parameters::walkSpeed` |

- **原点は足元**に置いてください。`position.y` がそのまま接地判定に使われます。
- エクスポート前に **Apply All Transforms**（`Ctrl+A` → All Transforms）を必ずかけてください。
  オブジェクトのスケールが 1 でないとアニメーションと噛み合いません。

---

## 4. ボーンとウェイト

> 静かに壊れる箇所です。エラーも警告も出ません。

**頂点あたりのボーン影響は 4 本までです**（`kNumMaxInfluence = 4`）。

これを超えると **5本目以降は黙って捨てられ、しかもウェイトの再正規化もされません**。
合計が 1.0 を割った頂点は原点方向に縮み、部分的にへこんだメッシュになります。

対策は2つ。**両方**やってください。

- **Blender 側** — Weight Paint → `Weights` → `Limit Total` を **4** で実行
- **エクスポータ側** — Data → Skinning → **`Include All Bone Influences` を OFF のまま**にする
  （既定で OFF。ON にすると 4 本を超えて書き出されます）

### その他

- **Data → Armature → `Export Deformation Bones Only` は ON 推奨。**
  ボーン数がそのまま定数バッファのサイズ（1ジョイント 128 バイト）になるので、
  コントローラボーンを出さないぶん軽くなります。
- **ボーン名は名前一致で紐付けられます**（メッシュ・スケルトン・アニメーションの3つ）。
  リネームすると対応が切れて、そのボーンだけ動かなくなります。日本語名も通りますが避けてください。

---

## 5. アニメーション

**複数クリップを 1 ファイルに入れられます。** クリップ名で引けます。

### 手順

1. 各モーションを **Action** として作る
2. **アクション名がそのままクリップ名になります。** 英語で意味のある名前を付けてください
3. 各アクションに **Fake User（盾アイコン）** を付ける。付けないと保存時に消えます
4. エクスポータ → Animation → **`Animation Mode: Actions`**（全アクションを個別クリップとして書き出す）
5. **`Always Sample Animations` は ON**（既定）。
   データは増えますが、補間方式の差異で崩れる事故を防げます

### 想定しているクリップ名

`Locomotion::State` と `ActionSystem::Phase` に対応させる想定です。

| クリップ名 | 対応する状態 | 再生方法 |
|---|---|---|
| `Idle` | `Ground`（入力なし） | Loop |
| `Run` | `Ground`（移動中） | Loop |
| `Boost` | `Rise` | Loop |
| `BoostDash` | `BoostDash` | Loop |
| `Step` | `Step` | Once |
| `Fall` | `Fall` | Loop |
| `Landing` | `Landing` | Once |
| `Overheat` | `Overheat` | Loop |
| `Shot` | `ActionSystem` の射撃中 | Once |
| `Stagger` | `Stagger`（よろけ） | Once |
| `Down` | `Down`（ダウン） | Once |
| `StandUp` | `StandUp`（起き上がり） | Once |

### ループするクリップ / 1回で止まるクリップ

- **Loop**（待機・走り・BD・落下）— 先頭と末尾のポーズを一致させてください
- **Once**（着地硬直・起き上がり・射撃・よろけ・ダウン）— 末尾の姿勢を保持したまま止まります。
  末尾が次の状態へ自然に繋がる姿勢になっているのが望ましいです

### 尺

`duration = mDuration / mTicksPerSecond` で秒として読まれます。
エンジンは 1/60 秒ずつ進めるので、**Blender を 60fps に設定**しておくと
フレーム数と一致して考えやすくなります。

技のフレームデータ（`resources/actions/*.json` の `startup` / `recovery`）とは
現状まだ同期していません。モーションの尺は目安で構いません。

### 避けること

**ボーンの非一様スケールのアニメーション**は法線が歪むので避けてください。
（逆転置行列を渡しているので一応対応はしていますが、素直ではありません）

---

## 6. テクスチャとマテリアル

**ベースカラーしか使われません。**
シェーダは `gMaterial.color * textureColor` にライティングを掛けるだけで、
**ノーマルマップもメタリック/ラフネスも読みません**。作っても無駄になります。

- 対応形式: PNG / JPG（WIC 経由、sRGB 強制）または DDS
- **ミップマップは自動生成されます。** 自分で用意する必要はありません
- **UV はエンジン側で上下反転される**ので、Blender のまま出してください

### マテリアルは複数持てます

メッシュが複数マテリアルを持つ場合、サブメッシュとして分割され、
それぞれ別テクスチャで描画されます（`Model::Initialize`）。

ただし **SRV ディスクリプタが 128 枠しかありません**（`DirectXCommon::kMaxSrvCount`）。
テクスチャ 1 枚で 1 枠なので、機体の種類 × マテリアル数が増えすぎないよう注意してください。

### メッシュ名にマテリアル番号が付きます

> 武器の出し分けで名前を使うので、ここを把握しておいてください。

glTF は「1オブジェクト × Nマテリアル」を N 個のメッシュに分割し、
**名前の末尾に `-0` `-1` を付けます**。

現在の `OO_run.glb` は、`body` というオブジェクトがマテリアル2つを持っているため、
エンジンからは次のように見えています。

```
[0] "body-0"  verts 6034  tris 4014  material 0
[1] "body-1"  verts 284   tris 180   material 1
```

`Model::SetSubMeshVisible(name, visible)` は `"Rifle"` を渡すと
`Rifle-0` `Rifle-1` … を**まとめて**切り替えるので、呼ぶ側はこの事情を意識しなくて構いません。
ただし**1オブジェクトのマテリアルは1つに抑えたほうが名前が素直になります**。

---

## 7. 武器の出し分け（ライフル / サーベル）

射撃でライフル、格闘でサーベル、のような持ち替えは
**武器を機体モデルに含めて、表示を切り替える**方式で実現します。

### なぜこの方式か

- エンジンは `aiMesh` 1つをサブメッシュ1つとして読むので、
  Blender でオブジェクトを分ければそれがそのまま切り替え単位になります
- 武器を手のボーンにスキニングしておけば、**表示を切り替えるだけで追従まで済みます**。
  追加の描画処理もボーン追従のコードも要りません

武器を別モデルとして持ちボーンに追従させる方式は、
**`Model` にボーンのワールド行列を取り出す API が無い**ため現時点では作れません。
武器を落とす・拾う・機体間で使い回す、といった要求が出てきたら追加を検討します。

### Blender 側でやること

1. **ライフルとサーベルを別オブジェクトにする。** 名前は `Rifle` / `Saber`（英語推奨）
2. それぞれ**アーマチュアにペアレント**し、`R_hand` / `L_hand` に
   **ウェイト 1.0 で全頂点を割り当てる**
   （Weight Paint ではなく、頂点グループを1つ作って全選択 → Assign が確実）
3. サーベルは**しまった位置ではなく、握っている位置**に置く。
   表示を消すだけなので、隠れている間はどこにあっても構いません
4. 武器のマテリアルは**1つずつ**にしておくと、名前が `Rifle-0` だけになって分かりやすくなります

現在のモデルには `R_hand` / `L_hand` ボーンが既にあるので、スキニング先としてそのまま使えます。

### エンジン側の API

```cpp
model_->SetSubMeshVisible("Rifle", false);   // ライフルをしまう
model_->SetSubMeshVisible("Saber", true);    // サーベルを出す
model_->ShowAllSubMeshes();                  // 全部戻す
```

`Battle Debug → Player → Sub Meshes` にサブメッシュ名の一覧とチェックボックスが出ます。
**実機で名前を確認しながら表示を試せる**ので、書き出した直後の確認はここが早いです。

### 技データとの接続（M5で実装）

技ごとに使う武器を JSON で宣言し、`Character` が
「実行中の技の武器だけ表示、他は非表示、技が無ければ既定の武器」を適用する形にします。

```json
{ "name": "MainShot", "input": "shot",  "weapon": "Rifle", ... }
{ "name": "MeleeN1",  "input": "melee", "weapon": "Saber", ... }
```

格闘そのものが M5 なので、この配線は M5 で入れます。
**素材側は先に作っておいて構いません。**

---

## 8. 読まれないもの

作っても反映されません。時間をかけないでください。

- シェイプキー（表情・モーフ）
- ノーマルマップ / PBR テクスチャ
- 頂点カラー
- カメラ・ライト
- 複数アーマチュア（1メッシュ1アーマチュア）
- IK / コンストレイント（ベイクされていれば結果は出ます）

---

## 9. 書き出し前チェックリスト

- [ ] Apply All Transforms 済み（スケール 1、回転 0）
- [ ] 原点が足元
- [ ] Modifier 適用済み（Armature 以外）
- [ ] `Limit Total = 4` 実行済み
- [ ] アクション名を英語で付け直し、Fake User 付き
- [ ] メッシュを三角形化（N-gon でも読めますが結果が予測しやすくなります）
- [ ] `Include All Bone Influences` が OFF
- [ ] `Animation Mode` が `Actions`
- [ ] フォルダ名とファイル名が一致
- [ ] 武器オブジェクトに英語名を付け、手のボーンにウェイト 1.0 で割り当て済み

---

## 10. 書き出した後の確認

読み込みに失敗しても**クラッシュはしません**。
問題があると Visual Studio の出力ウィンドウに警告が出ます。

```
[Animator] no animation clips in: resources/XXX/XXX.glb
[Animator] failed to load: ...
Animation clip not found: Idle in resources/XXX/XXX.glb
```

- **クリップが 0 本** → `Animation Mode` が `Actions` になっているか、
  アクションに Fake User が付いているかを確認
- **クリップ名が見つからない** → Blender のアクション名と、コード側で指定した名前の不一致

`Model::PlayAnimation` はクリップが取れなかった場合、
今流しているアニメーションをそのまま続けます。差し替えたのに見た目が変わらない場合は、
出力ウィンドウの警告を確認してください。

サブメッシュ名の付け間違いも同様に警告が出ます。

```
[Model] sub-mesh not found: Rifle
```

**名前の確認は `Battle Debug → Player → Sub Meshes` が最も早い**です。
実際に読み込まれた名前がそのまま並ぶので、`-0` の有無や綴りをその場で確認できます。

---

## 参照しているコード

| 内容 | 場所 |
|---|---|
| ファイルパス規約 | `EwanEngine/3D/Model.cpp` `CreateFromGLTF` |
| 座標系の変換 | `EwanEngine/3D/Model.cpp` `ReadNode` / `LoadModelFile` |
| ボーン影響数の上限 | `EwanEngine/3D/Model.h` `kNumMaxInfluence` |
| ウェイトの割り当て | `EwanEngine/3D/ModelResource.cpp` `Build` |
| クリップの読み込み | `EwanEngine/Animation/Animator.cpp` `LoadAnimationSet` |
| 再生方法の切り替え | `EwanEngine/3D/Model.cpp` `PlayAnimation` / `Update` |
| テクスチャの読み込み | `EwanEngine/Graphics/TextureManager.cpp` `LoadTextureFile` |
| サブメッシュの分割と命名 | `EwanEngine/3D/Model.cpp` `LoadModelFile`（`aiMesh` ごとに1つ） |
| 武器の表示切り替え | `EwanEngine/3D/Model.cpp` `SetSubMeshVisible` / `FindSubMeshIndex` |
