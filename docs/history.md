# これまでに入れた物と、決めたこと（日付順）

直下の CLAUDE.md の「これから」にあった日付ごとの記録を、2026-11-17 にここへ移した（毎回の会話に読み込まれる直下を短くするため）。
仕組みの中身は `docs/design/` の各文書が正。ここは「いつ・何を・誰と決めたか」の控え。**仕組みを足したら、ここに1行足す。**

- **2026-10-29 の作り替え（参考記事と照らした12項目）は全部入った**（2026-10-30 に CI が4つとも通り、master に入れた）。2026-10-30 にユーザーが Sandbox の画面で確認済み（移動・ジャンプ・インスペクタ・回転）。2フレーム同時に積むための後始末も済んだ（2026-10-30）。
- 2026-10-30: 外からの操作の窓口・絵の取り込み・起動テストが入った（`docs/design/remote_console.md`）。
- 2026-10-30: 当たり判定（`Collider` 部品と `Collision` システム、C# の `OnHit*`）が入った（`docs/design/collision.md`）。形を線で見る `ColliderGizmo` も。
- 2026-10-30: プレハブと C# からの生成・削除が入った（`docs/design/prefab.md`）。
- 2026-10-30: 画面の 2D（`UIRect`・`Image`・`Label` と `UI` システム）が入った（`docs/design/ui.md`）。エンジンの既定のフォントは Noto Sans JP（ライセンスの本文は `EwanEngine/resources/fonts/OFL.txt`。配布するときはフォントと一緒に入れる）。
- 2026-10-30: エディタを Hierarchy・Inspector・Assets の3枚に分けた（`docs/design/editor.md`）。
- 2026-10-30: 操作の流れの自動テスト（`-test`、`resources/tests/*.json`）が入った（`docs/design/tests.md`）。
- 2026-10-30: CI を直した（.NET 10、PR・手動でも動く、WARP で起動テストと自動テスト）。`-warp` を足した。
- 2026-10-31: Tab で Game / Debug ビュー（自由なカメラ）、Debug ビューでクリックで選ぶ（三角形に当てる）・ギズモ（ImGuizmo、`project/externals/ImGuizmo/`）・向きを示す立方体。元に戻す / やり直す（Ctrl+Z / Ctrl+Y、`ECS/EditorHistory`）。
- 2026-10-31: プロシージャルな空（`Sky`）とレイトレの影（`DirectionalLight.shadows`）が入った（`docs/design/sky_and_shadows.md`）。
- 2026-11-01: 時間を「固定の刻み＋DeltaTime」にした（前は 60fps 基準の整数フレームで dt を使わない決まりだった。ユーザーと決めた）。秒とフレームの両方で書ける・スロー・ヒットストップ（`docs/design/time.md`）。
- 2026-11-01: エディタの再生・一時停止・コマ送り・停止・持ち帰り（`ECS/PlayMode`。TomoEngine を参考に）。Debug は止まって始まる（ユーザーと決めた）。再生中は保存しない。
- 2026-11-01: 描画を HDR＋PBR にした（`docs/design/rendering.md`）。ECS の物は `Pbr` で描き、旧 API のゲームは Phong のまま（ユーザーと決めた）。映り込みは空を焼いて使う（レイトレの映り込みはしない、と決めた）。
- 2026-11-01: ゲームシーン（`docs/design/scenes.md`）。シーンは名前（ファイル名）で呼ぶ・C# の `Scene.Load`・シーンをまたぐ値は `GameState`（値だけ）・ルールは C# を付けた空のエンティティ・再生したまま移って停止で再生前のシーンへ・起動シーンは `game.json`（エディタは前回のシーン）・メニューバーの File / Scene と保存の確認（ユーザーと決めた）。足して読む（Additive）はまだ作らない。
- 2026-11-03: エフェクトの土台（`docs/design/effects.md`）。手本は Effekseer のノードの木・時間はフレーム基本・値は固定／範囲／始め→終わり／カーブ・大量の粒だけ GPU・ヒットストップで止まる（例外も書ける）・C# から名前で一発／置きっぱなし・編集は専用の窓＋自分のプレビュー（ユーザーと決めた）。今あるのは CPU の Sprite・Ring・Model・Ribbon と見た目の項目（UV の流れ・パラパラ漫画・ディゾルブ・縁の光）。同日、エフェクトエディタの窓も入った（`docs/design/effect_editor.md`。開き方はメニューの Effect・保存したときだけシーンへ映す・カーブはグラフで点をドラッグ・プレビューは暗い背景＋床のグリッド、をユーザーと決めた）。
- 2026-11-03: ImGui を日本語にした。操作の言葉（メニューの中身・ボタン・説明・欄の名前）は日本語、データの名前（部品・JSON のキー）とパネルの名前・ログは英語、フォントは全部 Noto Sans JP（ユーザーと決めた。`docs/design/editor.md` の「画面の言葉」）。
- 2026-11-03: ゲームの作り方の手引き（`docs/guide/`）。Markdown が正で、そこから HTML を作る（ユーザーと決めた）。エディタのメニューの Help から章を開ける。
- 2026-11-03: ゲームのフォルダ（`docs/design/games.md`）。1つの exe（`EwanEditor`）が `Games/<名前>/` を開く・新しいゲームはエディタの File と窓口の `game.new` で作る（ユーザーと決めた。TomoEngine と見比べて）。`project/Sandbox` は `Games/Sandbox` へ移し、`Sandbox.vcxproj` は無くした。
- 2026-11-04: 音（`docs/design/audio.md`）。ファイルの名前で呼び、必要な音だけ設定を書く・距離と左右まで（ドップラーと反響は無し）・既定はゲームの時間に従わない・BGM はシーンをまたぐ・グループ・エディタの試聴（ユーザーと決めた）。
- 2026-11-04: GPU の粒（`docs/design/effects.md` の「GPU の粒」）。ノードに `"simulation": "gpu"`。全部の粒を1つのプールでコンピュートシェーダが動かす・生きている粒だけ描く（ExecuteIndirect）・半透明は距離の箱で並べる・`forces`（空気の抵抗・風・渦・カールノイズ・床）・モデルの表面から出す。約 10 万粒で Development は 60 FPS のまま。
- 2026-11-06: 攻撃のデータの見本（`docs/guide/18_action.md`）。攻撃ごとの違いは `resources/moves/*.moves.json`、流す仕組みは C#（`MoveRunner`・`Health`）。**まだゲーム側の C# に置いている**（エンジンへ移すかは、何本か作ってから決める。ユーザーと決めた）。
- 2026-11-06: アニメーション（`docs/design/animation.md`）。C# が名前で言う（状態の表は作らない）・なめらかな切り替え・上半身・骨に物を付ける・イベントは見た目と音だけで C# へ知らせない・Inspector で止めたまま姿勢を見る（ユーザーと決めた）。
- 2026-11-07: アクションの土台を4つ足した。C# の部品どうしを `GetComponent<T>` で直接呼ぶ・光線と範囲（`Physics`）と子を探す（`FindChild`）・AI の入力元（`SetInput`）・歩く物の体（`CharacterBody`。`docs/design/character.md`）。
- 2026-11-07: エディタで部品を付けると、要るシステムが `"systems"` の標準の順番の位置へ自動で入る（元に戻すと外れる）。手で書いたファイルで足りなければ、開くときに問題として報告する（ユーザーと決めた。`docs/design/scenes.md`）。
- 2026-11-08: エクスプローラーのファイルを Assets に落とすと `resources/` へ取り込む（拡張子で振り分け・同じ名前は上書き / 別の名前 / やめるを聞く・上書きしたモデルは読み直す。ユーザーと決めた。`docs/design/editor.md` の Assets）。
- 2026-11-08: コライダーを分かりやすくした（ユーザーが練習で気づいた3つ）。選んだ物の形はいつも線で出る・止めている間も形を作る・隠れた所は薄く透ける／レイヤーと当たる相手はシーンとプレハブにある名前から選ぶ（表のファイルは作らない）／エディタで付けた Collider は押し離す形で始め、CharacterBody は床にならない相手と足元のずれを Inspector で知らせる（ユーザーと決めた。`docs/design/collision.md`・`character.md`）。
- 2026-11-09: コマンドパレット（P。再生中は Ctrl+Shift+P）とパネルの出し入れ（✕ で閉じる・Window メニュー・imgui.ini に覚える）。並べるのはパネルとエディタの命令、中身はなるべく窓口の命令を呼ぶ。一時停止は Ctrl+Shift+Space へ移した。TomoEngine と見比べてユーザーと決めた（`docs/design/editor.md`）。同日、パネルの配置のテンプレ（Window から保存・戻す。エンジンに1つ `resources/templates/editor_layout.ini`。imgui.ini の無いゲームもこれで始まる）。同日、Debug ビューでもゲームを操作できるようにした（キーとパッドはゲームへ。右ボタンで飛んでいる間だけカメラ。道具と「寄る」は W/E/R/F をやめてボタンに。ユーザーと決めた）。
- 2026-11-09: UI エディタを設計した（`docs/design/ui_editor.md`。TomoEngine と見比べてユーザーと決めた）。UI はエンティティのまま・編集は専用の UI パネル・置き方は Unity と同じ（伸びる・親子）・最初は「置き方と部品（ゲージ・9 スライス・ボタン）→ UI パネル」まで。動きと状態ごとの見た目はその後。同日 ①a（伸びる置き方と UI の親子。`ECS/UI/UILayout`）と ①b（ゲージの塗り・9 スライス・ボタンと C# の `OnUIAction`・四角の中の文字）を作った。同日 ②（UI パネル: UI だけを描いた絵の上で選ぶ・動かす・伸ばす・吸い付き・アンカーのプリセット・+ UI。`UIPreview`・`UIEdit`）も作った。
- 2026-11-10: UI エディタの ③（状態ごとの見た目と動き）を設計した（`docs/design/ui_editor.md` の「③」。TomoEngine と見比べてユーザーと決めた）。状態は違う値だけ書いて自動で補間・動きは `.uimotion.json` を名前で呼ぶ・C# と show / hide / 状態で自動で流す・UI パネルの下のタイムライン＋録画。保存してある値は書き換えず「見た目の上書き」に重ねる。同日 ③a（`UIStates`・`UIRect.scale` / `opacity`・UI パネルの「状態」の欄・C# の `SetUIState`）を作った。同日 ③b（`.uimotion.json`・`UIMotion`・C# の `PlayUIMotion` / `ShowUI` / `HideUI`）・③c（UI パネルの下のタイムライン＋録画。`UIMotionEditor`）・③d（パッド・キーで選ぶ。`UISystem::focus`・`selectFirst`・C# の `FocusUI`）も作った。台本の間は UI が OS のマウス・キーを読まない。
- 2026-11-11: カメラを設計した（`docs/design/camera.md`。TomoEngine と見比べてユーザーと決めた）。カメラに `CameraFollow` を付けて相手を名前で追う・回すのは相手の `InputCommand` の `Look`・最初は追従＋回す＋壁で寄る・揺れ・切り替え＋ブレンド・止めている間も追った位置を見せる。同日、全部作った（`ECS/CameraRig`。見本のシーン `camera`・台本 `camera_follow`・手引き 20 章）。
- 2026-11-11: Debug 版を配る形にした（`project/tools/package/package.mjs`。exe/ にそのまま動く物と .NET を同梱・project/ に git に入っているソース）。C# は csproj が無くても作ってある dll を読み、dotnet の無い PC では作り直さない・D3D12 の検査で止めるのはデバッガのときだけ・GPU 側の検査は `-gpuvalidation`（ユーザーと決めた）。同日、エディタの File →「配布物を作る...」の窓（`Debug/PackageWindow`。中身は package.mjs を呼ぶだけ）。2026-11-12: その窓でタイトルバーの文字（game.json の `"title"`）を決める・今のパネルの配置（imgui.ini）を配布物に入れる（`--layout`）。
- 2026-11-13: コードは基本ユーザーが書き、Claude は実装の手順書を作ることにした（直下の CLAUDE.md の「進め方」）。
- 2026-11-14: 台本は全部 `"scene"` を書く形にした（起動シーンに左右されない。`-scene` を付けたときもそのシーンへ戻す）。
- 2026-11-14: MeshRenderer の `shading` で描き方を選ぶ（pbr / toon / phong / unlit。値は Material・描き方ごとに別のシェーダとパイプライン・共通は `shaders/Lighting.hlsli`。ユーザーと決めた。`docs/design/rendering.md`）。
- 2026-11-14: 輪郭線（インバーテッドハル。パイプライン `Outline`・Material の `outlineWidth`）とトゥーンの網点・ハッチング（画面に貼り付く・段ごとに `toonBandFills`）。ユーザーと決めた。`docs/design/rendering.md`。
- 2026-11-16: 霧（`Fog` 部品。距離＋高さ・物のシェーダの最後で掛ける・色は決めた色か空の色。ユーザーと決めた。`docs/design/rendering.md`）。
- 2026-11-16: ゲームの流れ（Game Flow Editor。メニューバーの Game）。シーンを箱・出口の名前の線で描き、C# は `Scene.Exit("clear")` で行き先を知らない・シーンをまたぐ値を宣言する（初期値・書き間違いの報告）・ノードはシーンだけ・セーブは後で。サムザップの Spica.Navigation を参考にユーザーと決めた（`docs/design/game_flow.md`）。
- 2026-11-17: ECS・描画の土台・C# の設計文書を書いた（`docs/design/ecs.md`・`graphics.md`・`scripting.md`。「なぜ」だけで、細かい決まりはフォルダの CLAUDE.md のまま）。同日、C++ の書き方の決まり（`project/EwanEngine/CLAUDE.md`）・共有の定数を変えない・エンジンにゲームの話を書かない範囲・`externals/` を書き換えない、を足し、直下の CLAUDE.md の日付の記録をここへ移して「いつ読むか」の表を足した。どれも他のエンジンの文書と見比べてユーザーと決めた。
- 2026-11-20: 入力の割り当てをエディタで直す仕組みを設計した（`docs/design/input_map_editor.md`。作る人がゲームの既定の割り当てを直す・専用の窓・変えたらすぐ保存・遊ぶ人の設定画面は作らない。ユーザーと決めた）。① 表の書き出しと `InputMapLibrary`（同じファイルの表を1つにして配る・保存と書き換えですぐ効く・状態は名前で引き継ぐ・窓口の `inputmap.*`・台本 `input_map`）。
- 2026-11-20: 入力の割り当ての ②（`InputMapEditor`。メニューの Game → Input Map Editor・札を押してキーかパッドを押して決める・右クリックで一覧から・待つ間と離すまではゲームへ渡さない `EditorView::IsCapturingInput`・重なりに印・使っている所を探す・窓口の `inputmap.editor` / `inputmap.capture`・台本 `editor/input_map_editor`）。
- 2026-11-24: Sandbox の `Shooter` に `automatic`（押している間撃ち続ける）・`Shot` に `hitShake`・プレハブ `PlayerShot`（全方位シューティング ③。`docs/impl/shooter_3_fire.md`）。`AL4_2_battle` の壁の `layer` を `wall` にそろえ、抜けていた `wall2` の `Collider` を足した。
- 2026-11-24: マウスを入力の割り当てに書ける（`Mouse.Aim` はプレイヤーからカーソルの下の地面への向きをスティックと同じ2軸で・最後に触った方を使う。`Mouse.Left` / `Right` / `Middle` はゲームの絵の上で押し始めた物だけ）。Input Map Editor では押して決めるでは拾わず一覧から。台本の間 `PlayerInput` は OS の入力を読まない（本物のマウスで台本が落ちたため）。
- 2026-11-25: Sandbox の `Dodge`（回避。移動の入力の方へ・無ければ狙う向き・出始めだけ無敵・回避中は撃てない・待ち時間。ユーザーと決めた。`docs/impl/shooter_4_dodge.md`）。`Shooter.Blocked`・`CameraPlane`。
- 2026-11-25: 回避の間、見た目だけを動く方へ転がす（Sandbox の `DodgeRoll`。`AL4_2_battle` の player の見た目を子の `PlayerModel` に分けた。player を回すと狙う向き・当たり・カメラの見る点まで回るため。ユーザーと決めた）。
