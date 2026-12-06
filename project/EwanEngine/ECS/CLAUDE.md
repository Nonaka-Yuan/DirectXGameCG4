# ECS の約束（`project/EwanEngine/ECS/`）

ECS 本体・部品・システム・シーンの JSON・ImGui のエディタ・入力。全体の決まりはリポジトリ直下の CLAUDE.md、なぜこの形かは `docs/design/ecs.md`。

## エンティティ・部品・システム
- **エンティティ**は番号＋名前＋部品の入れ物。振る舞いは持たない。
- **部品は C++ の型ではなく `ComponentRegistry` の番号で見分ける**（C# の部品も同じ表）。C++ からは `entity.Get<T>()` でよい。
- 新しい部品・システムは `Register` を1回呼ぶ（エンジンの分は `BuiltinEcs.cpp`）。**static 初期化の自動登録はしない**（静的ライブラリでは使われない .obj がリンカに捨てられる）。
- 部品は **保存する値** と **`runtime`（実行時だけ・GPU の物）** を分ける。`runtime` はシステムが初めて触ったときに作る。
- `Inspect()` を書かなければ、`Save()` の JSON から編集欄が自動で出る（`JsonInspector`）。キーの名前が `color` / `...Color` の 3〜4 個の数は、色の欄（MeshRenderer と同じ `ColorEdit`）になる。色のキーはこの名前にする。
- **エディタで止めている間は `RunsWhileStopped` のシステムだけ回る**（既定は false）。値から結果を計算するだけのシステム（行列・描画の準備・UI）は true にし、その中でゲームを進める処理は `World::IsSimulating` で分ける（`docs/design/editor.md` の再生・停止）。
- **時間は `world.Clock()`。** 動く物は毎秒の値 × `DeltaTime()`、フレームで数える物は `FrameDelta()` を足す（`docs/design/time.md`）。
- **システムの順番はシーンの JSON の `"systems"` に書く。** 動かすものは Transform より前（後だと1フレーム遅れる）。
- **部品に要るシステムは `Register` の第2引数に書き、新しいシステムは `SceneSystems.cpp` の標準の順番の表にも足す。** エディタで部品を付けると自動で入り、手で書いたファイルで足りなければ開くときに問題になる（`docs/design/scenes.md`）。
- **消す・付け外し・読み直しは予約して、更新の頭で実行する。**（ImGui のパネルや C# の入れ替えの途中で構造を変えない）
- GPU の物を持つ物（描画用の分身など）を消すときは `DeferDelete` / `ReleaseAfterGpu` に渡す（GPU は最大2フレーム遅れて描いている。`Graphics/CLAUDE.md`）。
- 登録されていない部品・システムは動かさないが、**保存では消さずに書き戻す。**
- シーンの JSON は並び順を保って読む（部品の並び＝Behaviour が呼ばれる順）。保存では小数を6桁に丸め、`SceneSerializer::ToText` で書く（数・文字・真偽だけの配列は1行。git の差分を読めるように）。部品の中のキーは辞書順になる。
- 名前で探すのは `World::FindByName`（名前の索引を引く。同じ名前なら World に入っている順で先の物）。**毎フレーム全部を回して名前や親を探さない**（物の数の2乗になる。木がほしければ `Hierarchy::BuildTree` を1回）。
- 外からの操作の窓口の命令（`entity.*` `scene.*` `input.press`）は `EcsSceneCommands.cpp`。シーンが入るときに載せ、出るときに外す（`docs/design/remote_console.md`）。

## MVC の考え方を ECS で守る
| MVC | ECS |
|---|---|
| Model | 部品の保存する値 |
| Controller | システムの `Update`、C# の Behaviour、入力元 |
| View | システムの `Draw` と描画用の GPU の物 |

- 依存は **Update → 部品の値 → Draw** の一方向。**Update は描画を知らない。Draw は値を読むだけで書き換えない。**
- 部品は GPU の物を持たない（`Components.h` は DX12 にも assimp にも依存しない）。GPU の物は `RenderSystem` の「描画用の分身」が持ち、行列や色を GPU へ送るのも `Draw`。`RenderSystem` は描く物を `RenderQueue` に集め、ソートキー（不透明/半透明 → パイプライン → 共有メッシュ → 深度）で並べてから描く。

## 入力（`Input/`）
入力元（`PlayerInput`・C# の `Entity.SetInput`）は `InputCommand` の `source` に生の値を書くだけ → `InputCommand` システムが「押した瞬間・ダブルタップ・単押し確定」を作る → 使う側は名前で読む。判定を入力元から切り離してあるので、AI にも人間と同じ判定が掛かる。割り当てと猶予（`doubleTapSeconds`）は `resources/input/*.json`。猶予は人の手の速さなので `UnscaledDeltaTime` で数える（スローで伸びない）。
窓口の `input.press` も入力元の1つ（`source` に重ねるだけ）なので、同じ判定を通る。
マウスは `PlayerInputSystem` だけが渡す: `Mouse.Aim` は `ReadAxis2` では 0 で、エンティティの位置から埋める（最後に触った方は `PlayerInput` の runtime）。ボタンはゲームの絵の上で押し始めた物だけ（`MouseButtons`。`ReadButton` に渡さなければ生の値＝エディタの札）。**台本（`-test`）の間、`PlayerInput` は OS の入力を読まない。**
割り当ての表は `InputMapLibrary` がパスごとに1つにして配る（保存・書き換えで差し替わり、`InputCommand` は状態を名前で引き継ぐ）。**配る表は書き換えず、写しを直して `Save`**（`docs/design/input_map_editor.md`）。

## プレハブ（`Prefab.h`）
- `resources/prefabs/<名前>.json`（シーンの "entities" と同じ形。最初の1つが親）。出すのはすぐ・消すのは予約で、消すときは子とプレハブの部品もまとめて（`Prefab::DestroyTree`）。
- 出すたびに名前を付け直す（`Shot#2`）。親は名前で指すので、同じ名前が2つあると子が違う親に付くため。
- シーンに置いたものは `"prefab"` と違う所だけを保存する。**プレハブの子はシーンに書かない**（`IsPrefabChild`）。部品の `Save()` の形を変えると、違いの取り方（`Prefab::SaveInstance`）にも効く。詳しくは `docs/design/prefab.md`。

## エディタ（`SceneEditor`・`AssetBrowser`・`Hierarchy`）
- Hierarchy・Inspector・Assets の3枚（Debug だけ）。**操作の言葉は日本語、データの名前（部品・キー）とパネルの名前は英語**（`docs/design/editor.md` の「画面の言葉」）。
- インスペクタの欄の名前と説明は `EditorLabels` の表から引く（`EditorLabels::Label("key")` と `Help("key")`）。**部品にキーを足したら表にも足す。**
- 親子の操作は `Hierarchy::`（`SetParent` は位置そのまま、`Rename` は子の parent も書き換える）。**名前を変えるのは `World::Rename` だけ**（名前の索引も直す。`Entity::SetName` は World しか呼べない）。子の parent も直すなら `Hierarchy::Rename`。
- **親の名前は `Hierarchy::ParentName` で読む**（UI は UIRect の `parent`、それ以外は Transform の `parent`）。親子を辿るコードを足すときに Transform の parent を直接見ない（UI の親子を取りこぼす）。
- 外のファイルの取り込みは `AssetImport`（ImGui に依存しない）。OS から落とされたファイルは `WinApp::TakeDroppedFiles` を Assets が取りに来る。
- エディタの操作は窓口の命令にもする（マウスを使わずに確かめるため）。詳しくは `docs/design/editor.md`。
- **パネルは `ImGui::Begin` ではなく `EditorPanels::Begin`**（閉じられる・Window メニューとコマンドパレットに出る。false なら End を呼ばない）。エディタの操作を足したら、コマンドパレットの命令（DataDrivenGame の `RegisterPaletteCommands`）にも足す。
- `Inspect()` からシーンのほかの物を読むときは `InspectContext`（読むだけ）。人が付けたときだけの初めの値は `OnAddedInEditor` に書き、**`Load` の既定値は変えない**（書いていないキーの意味が変わる）。
- Game / Debug ビューの状態は `EditorView`（ImGui に依存しない）。**Debug ビューの間、RenderSystem は自由なカメラで描く。PlayerInput はキーとパッドを読むが、右ボタンで飛んでいる間（`EditorView::IsEditorUsingKeys`）は読まない。** Input Map Editor が割り当てを押して決めている間（`EditorView::IsCapturingInput`。離すまで）も読まない。新しく「OS の入力を読むシステム」を足すときも同じにする。Debug ビューのエディタの操作はマウスとボタンで（キーを足すとゲームとぶつかる）。
- **エディタで値・構造を変える操作を足したら、`EditorHistory` に残す**（値は前の写しを取ってから変えて `RecordModify`、作ったら `RecordCreate`、消す前に `RecordDelete`）。残さないと Ctrl+Z で戻せない。
- `SceneEditorGizmo.cpp` で `SetCursorScreenPos` で位置を戻したら、`Dummy` を1つ置く（何も置かずに窓を閉じると ImGui の確認で止まる。2026-10-31 にこれで落ちた）。

## シーンの切り替え（`SceneFlow`・`SceneCatalog`・`GameState`・`SceneMenu`）
- シーンは `resources/scenes/` のファイル名で呼ぶ（フォルダは含めない。同じ名前が2つあれば開けない）。開くのは `SceneFlow::Open`（**切り替えるたびに EcsScene を作り直す**）。
- シーンをまたぐ値は `GameState`（値だけ。再生を始めたときに写し、停止で戻す）。物を残す仕組みは作らない。
- 再生中に移ると、停止の戻り先（`PlayOrigin`）を `Finalize` → `SceneFlow` → 次の `Initialize` へ渡す。EcsScene の初期化・後始末を変えるときはこの受け渡しを崩さない。
- 窓口の命令はシーンが替わると載せ直す。外すのは1回だけ（`commandsRegistered_`。外したシーンは GPU を待ってから壊れ、そのときには次のシーンが同じ名前で載せている）。
- 保存していない変更は `EditorHistory::IsDirty`。保存・読み直しで `MarkSaved`。詳しくは `docs/design/scenes.md`。
- 出口の名前で移るのは `GameFlow`（ImGui に依存しない。表を読む・確かめる・`TakeExit`・初期値）。エディタは `GameFlowEditor`（DataDrivenGame が持つ）。**GameState のキーを C# から読み書きする所を足したら `GameFlow::CheckAccess` も通す**（`docs/design/game_flow.md`）。

## 画面の 2D（`UI/`）
- 2D を描くシステムは `Draw` ではなく `DrawUI` に書く（トーンマップの後の画面の絵に描く。`Draw` に書くと UI の色が丸められる）。
- `UIRect`（場所）と `Image` / `Label`（中身）。値は基準の 1920x1080 で書き、`UI` システムが画面の高さに合わせて伸縮する。`"systems"` では Render の後。
- 置き方は Unity の RectTransform と同じ（anchorMin / anchorMax・親子）。四角を解くのは `UILayout`（描画に依存しない。窓口・Hierarchy・UISystem が同じ関数を使う）。
- 3D の点に置く UI（`worldAnchor`・`worldFollow`）は、根の UI の親を「点を写した所」に替えるだけ（`UILayout` の `RootParent`）。写すのは RenderSystem が直前に描いたカメラ（`EditorView::GetLastView`）。UI は 3D の物の子にしない（Hierarchy の親子が崩れる）。
- UI パネル（Debug）は、ゲームと同じ `UISystem::DrawTo` で自分の描き先（`UIPreview`）に描く。**UI の描き方を変えるときは `DrawTo` を直す**（ゲームの絵とパネルが同じ見た目のまま）。パネルの操作の中身は `UIEdit`（ImGui に依存しない。窓口 `ui.drag` などと同じ）。
- **状態ごとの見た目（`UIStates`）は保存してある値を書き換えない。** 重ねた値は `runtime.shown` に持ち、描くとき（`Resolve(..., shown = true)`）だけ使う。当たり・エディタの操作は保存してある値。状態と動きを重ねた値は UIRect の `runtime.shown`（`UIMotions::Compose`）。**UI の編集の入口を足すときは `SceneEditor::BeginUIEdit` で包む**（録画中は動きのキーへ・状態を直している間は UIStates へ入れ替わる）。詳しくは `docs/design/ui_editor.md` の ③。
- 動きのファイルは `resources/ui/motions/*.uimotion.json`（`UIMotionLibrary`。書き換えで読み直す）。知らないキーは問題として報告するので、キーを足したら `UIMotionAsset::Parse` の表にも足す。
- ButtonComponent::State を足したら、窓口の `ui.rect` の名前の表（`kStates`）と `UIStates.cpp` の `ButtonStateName` も（2026-11-10 に足し忘れて表の外を読んで落ちた）。
- Sprite・Text・Font は UISystem が持つ（作る・捨てるのは Update、捨てるのは DeferDelete）。フォントは実際の字の大きさごとに作って覚える。詳しくは `docs/design/ui.md`。

## カメラ（`CameraRig`）
- 使うカメラは CameraSystem が決める（priority・CameraZone・ブレンド・揺れ）。**カメラを読むコードは `CameraRig::Used` で取り、`runtime.view` / `fovDegrees` を使う**（「最初の active」を自分で探さない。優先度とブレンドで違うカメラを見ることになる）。
- **カメラの Transform は書き換えない。** 追従・ブレンド・揺れは runtime の見せる姿勢だけ。詳しくは `docs/design/camera.md`。

## 当たり判定（`Collision/`）
- `Collider` 部品と `Collision` システム。**`"systems"` では Transform の後・Camera の前**（ワールドの位置で判定し、押し離したら行列を作り直す）。
- 当たりを知らされるのは、相手の `layer` を自分の `hits` に書いた側だけ。結果は `runtime.hits`（Enter / Stay / Exit）で、読むのは次の更新の Behaviours。
- **止めている間も形（`runtime.shape`）だけは作る**（線で見るため）。当たり・押し離しは再生中だけ。
- 形の計算は `Physics/ShapeContact`（ECS に依存しない）。中ではカプセルと箱の2種類だけ。詳しくは `docs/design/collision.md`。
- 形を線で見るのは `ColliderGizmo` システム（View。`runtime.shape` を読むだけ）。切り替えは static の `visible`（シーンの読み直しでシステムが作り直されても消えないように）。
- 光線と範囲の問い合わせは `PhysicsQuery`（前の Collision の形を読むだけ）。

## キャラの体（`Collision/CharacterBody`）
- `CharacterBody` 部品とシステム。**`"systems"` では動かすものの後・Transform の前。** 動かす側は `RequestMove` か `runtime.velocity` で頼み、Transform を書かない。
- 動かない壁と床はここで、動く物どうしは `Collision` で解く。詳しくは `docs/design/character.md`。

## エフェクト（`Effects/`）
- `EffectEmitter` 部品と `Effects` システム。**`"systems"` では Render の後・UI の前**（Render が使ったカメラで、Render の描いた絵に重ねる）。
- 粒は `EffectInstance`（CPU だけ・GPU を知らない）が部品の runtime に持つ。描くのは Draw で粒を読むだけ。絵（テクスチャ）とモデルは Update で読む。
- GPU の粒（`"simulation": "gpu"`）は `EffectGpuParticles`。更新は頼みを覚えるだけで、計算も描くのも `Draw` の頭（`docs/design/effects.md` の「GPU の粒」）。
- エフェクトエディタ（`EffectEditor`。Debug だけ）は DataDrivenGame が持つ（シーンを切り替えても消えない）。この窓に触っている間は SceneMenu / SceneEditor の Ctrl+S / Ctrl+Z を効かせない（`EffectEditor::HasFocus`）。詳しくは `docs/design/effect_editor.md`。
- GPU の粒の並び（`Particle`）は `EffectParticle.hlsli`・`EffectGpuSprite.VS.hlsl`・`EffectGpuParticles.cpp` の3か所で同じにする（VS は自分で持っていて static_assert が効かない）。
- 4つの描き方は PS が1つ（`EffectSurface.PS.hlsl`）で、GPU へ送る並び（`SurfaceGpu` など）は `EffectCommon.hlsli` と各 VS と1対1（`static_assert` で大きさを縛ってある）。
- ファイルは名前で引く（`EffectLibrary`）。書き換えを見て読み直す。**知らないキーは問題として報告する**ので、キーを足したら `EffectAsset.cpp` の `CheckKeys` にも足す。詳しくは `docs/design/effects.md`。

## アニメーション（`Animation`・`BoneAttachment`・`AnimationEvents`）
- 進めるのは `RenderSystem::Update`（Model を持っているのが描画の分身で、見た目だけなので）。**C# に長さ・終わったか・骨の場所を読ませない。** イベントも見た目と音だけ。
- 骨に付けた物の行列を合わせるのは Render の Update なので、Behaviours と Collision には前の更新の場所が見える。詳しくは `docs/design/animation.md`。

## 音（`Audio/`）
- `AudioSource` 部品と `Audio` システム。**`"systems"` では Effects の後。** 音そのものは `GameAudio`（シーンではなくゲームが持つ。BGM がシーンをまたぐため）。
- **音は聞こえるだけ。** ゲームのロジックは音の状態を読まない。再生を止めたら `GameAudio::StopAll`。詳しくは `docs/design/audio.md`。

## ハマりどころ
- nlohmann の `value()` は**コピーを返す**。`x.value(...).items()` を範囲 for に直接書くと、消えた map を辿って落ちる。いったん変数に受ける。
- ImGui の文字は Noto Sans JP（日本語が出る）。ただし C++ の文字列で `\n` を node や bash 越しに書き換えると本物の改行になってコンパイルが止まる。日本語の文字列を足すときは Edit で。
