# CG4 / EwanEngine

DirectX 12 の自作エンジン **EwanEngine** と、その上のゲームのリポジトリ。
今は **ECS＋データ駆動への作り替え中**（2026-10-30 に `ecs-overhaul` の作業を master に入れた）。

## 文書の置き方
- **`docs/guide/`（ゲームの作り方の手引き）**: エンジンを使ってゲームを作る人向け。**仕組みを足す・使い方を変えたら、同じ作業の中で手引きの章も直し**（無ければ章を足す。章の頭の日付も）、`node project/tools/guide/build.mjs` で HTML（`docs/guide/html/`。エディタのメニューの Help から開く）を作り直す。正は Markdown。付録の部品の一覧は `ECS/EditorLabels.cpp` から作る。
- **ここ（直下の CLAUDE.md）**: どこを触っても守る決まり・構成・索引・ビルドと確認・進め方・これから。
- **フォルダの CLAUDE.md**: そのフォルダの約束とハマりどころ（そのフォルダのファイルを読むときに読み込まれる）。
- **`docs/design/<仕組み>.md`**: 仕組みを1つ作ったら1本足す（なぜ要るか・形・決まり・使い方・気をつけること）。
- 決まりを足すときは、いちばん狭い場所に書く。2か所に同じことを書かない（直下には1行と行き先だけ）。

## 目標
- エンジンは **ECS**。ゲームの中身は **シーンの JSON と C# のスクリプト** で作る。
- **C++ を書くのは「エンジンに機能を足すとき」だけ。** ゲーム固有の振る舞いを C++ に書かない。
- 新しい仕組みは「データに名前で書けるか」を基準に作る（JSON に名前で書ける＝登録表に載る）。

## 崩してはいけない決まり
- **更新は固定の刻み、動く物は「毎秒の値 × DeltaTime」。** 刻みは `kFixedDeltaTime`（60Hz）、ゲームの時間は `world.Clock()`（C# は `Time`）。描画ごとの可変 dt にしない（同じ入力なら同じ結果を保つ）。時間は秒でもフレーム（1/60 秒）でも書ける。格闘の発生・硬直はフレーム、猶予や寿命は秒（`docs/design/time.md`）。
- **挙動の根拠は JSON の値（秒・フレーム）。** アニメーションの長さを根拠にしない。JSON の時間のキーは単位を名前に書く（`lifeSeconds`・`spinFrames`）。
- **AI も人も `InputCommand` だけを出す。** 動かす側は誰が入れたかを知らない。
- **ロジックを描画に依存させない。** Update → 部品の値 → Draw の一方向（`ECS/CLAUDE.md` の「MVC」）。
- **機体名・ゲーム名でコードを分岐させない。** 違いは名前をキーにした JSON に置く。
- **構造の変更（消す・付け外し・読み直し）は予約して、更新の頭で実行する。**
- **GPU は最大2フレーム遅れて描いている。** GPU の物は `DeferDelete` / `ReleaseAfterGpu` / `FreeSrvIndex` で捨て、CPU が毎フレーム書くバッファは同じ場所に書かない（`Graphics/CLAUDE.md`）。
- **サブシステムを作る順・壊す順は `Framework/EngineContext.cpp` の表1つ。** 新しいコードは `EngineContext::Get()` から取る。
- 読み込む表は「ファイルが無ければ既定値で動く」。JSON のキーを打ち間違えても黙って既定値になるので、値を縛る確認を添える。
- 直してほしい物のログは `Log` ではなく `ReportProblem`（C# は `Debug.LogError`）。起動テストはこの数で落ちる。

## 構成
| 場所 | 中身 | 約束 |
|---|---|---|
| `project/EwanEngine/` | エンジン（静的ライブラリ）。メインループは `EwanEngine::Run(factory)`、ゲームは `IGame` を実装 | |
| `project/EwanEngine/ECS/` | ECS 本体・部品・システム・シーンの JSON・ImGui のエディタ・入力 | `ECS/CLAUDE.md` |
| `project/EwanEngine/Graphics/`, `Base/` | 描画・パイプライン・DX12 の土台（2フレーム同時） | `Graphics/CLAUDE.md` |
| `project/EwanEngine/Scripting/` | C# の組み込み（C++ 側）と `Managed/`（C# 側の API） | `Scripting/CLAUDE.md` |
| `project/EwanEngine/Debug/`, `Framework/` | 外からの操作の窓口・起動の引数・メインループ | `docs/design/remote_console.md` |
| `project/EwanEditor/` | exe（エディタ兼プレイヤー）。`Games/` のゲームを1つ開く。中身は `main.cpp` 1つ | `docs/design/games.md` |
| `Games/<名前>/` | ゲーム。中身は `game.json`・`resources/` の JSON・`scripts/` の C# だけ。`Games/Sandbox` が試し場 | `docs/design/games.md` |
| `docs/guide/` | ゲームの作り方の手引き（Markdown が正。`html/` は `project/tools/guide/build.mjs` で作る） | 上の「文書の置き方」 |
| `project/tools/gen/` | Sandbox の仮の素材を計算で作る（人形 `gen_robot.mjs`・音 `gen_sounds.mjs`） | |
| `project/tools/package/` | 配る形を作る（`package.mjs`。exe/ と project/・.NET 同梱・起動テスト。手引き 21 章） | `docs/design/games.md` の「配る」 |
| `project/tools/ewan/` | 窓口のクライアント（`ewanctl.mjs`）と MCP サーバー（`mcp.mjs`。直下の `.mcp.json` で登録） | |
| `project/ThrustLimit/`, `project/Convoy/` | 旧 API（WorldTransform / Model を直接使う）のゲーム。**Sandbox で固めてから移す。今は触らない**。ThrustLimit は 2026-10-30 にソリューションから外した（ファイルは残してある。エンジンの API 変更でビルドが通らないため） | |
| `project/Common.props` | エンジンとゲームで揃える設定（/MT と USE_IMGUI など。食い違うと原因の見えないクラッシュ） | |
| `generated/` | ビルドの出力（.gitignore 済み）。exe は `generated/outputs/<名前>/<構成>/` | |

## 設計文書（`docs/design/`）
| 文書 | 中身 |
|---|---|
| `docs/design/remote_console.md` | 外からの操作の窓口（名前付きパイプ・MCP）・画面の取り込み・起動テスト（`-smoke`） |
| `docs/design/collision.md` | 当たり判定（`Collider` の形・`layer` と `hits`・押し離し・C# の `OnHitEnter` など） |
| `docs/design/character.md` | キャラの体（`CharacterBody`。重力・床・壁・坂・段差・`Move` と `SetVelocity`・Collision との受け持ち） |
| `docs/design/prefab.md` | プレハブ（ひな形・シーンに置くと違う所だけ保存・C# の `Instantiate` / `Destroy`・名前の付け直し） |
| `docs/design/ui.md` | 画面の 2D（`UIRect` と `Image` / `Label`・基準 1920x1080・フォント） |
| `docs/design/ui_editor.md` | UI エディタ（エンティティのまま・専用の UI パネル・Unity と同じ置き方・ゲージ・9 スライス・ボタン・③ 状態ごとの見た目・動き（`.uimotion.json`）とタイムライン＋録画・パッド・キーで選ぶ） |
| `docs/design/camera.md` | カメラ（カメラに付ける `CameraFollow`・相手の `Look` で回す・壁で寄る・保存してある Transform は書き換えず見せる姿勢に・揺れ・`priority` とブレンド・`CameraZone`） |
| `docs/design/editor.md` | エディタ（画面の言葉は日本語・データの名前は英語と `EditorLabels`・Hierarchy の木・親を変えても位置はそのまま・Assets・プレハブの書き出し・Tab で Game / Debug ビュー・クリックで選ぶ・ギズモ・再生と停止・窓口からの操作） |
| `docs/design/tests.md` | 操作の流れの自動テスト（`-test`・台本の JSON・1回の描画に更新1回） |
| `docs/design/time.md` | ゲームの時間（固定の刻み＋DeltaTime・秒とフレーム・スロー・ヒットストップ・C# の `Time`） |
| `docs/design/rendering.md` | 描画の流れ（HDR とトーンマップ・ブルーム・PBR の `Material`・空を焼いた映り込み・点光源とスポットライト・レイトレの AO・UI は `DrawUI`） |
| `docs/design/sky_and_shadows.md` | 空（`Sky`。大気の散乱／グラデーション・流れる雲）とレイトレの影（DXR 1.1 の RayQuery・BLAS / TLAS）・空からの環境光 |
| `docs/design/effects.md` | エフェクト（Effekseer 風のノードの木・`.effect.json`・値の4つの形・フレームで書く・`EffectEmitter` と `Effects`・C# の `Effect.Play`・見た目だけ・書き換えで読み直し） |
| `docs/design/effect_editor.md` | エフェクトエディタ（メニューの Effect・自分のプレビュー・木・値の4つの形の欄とカーブ・時間軸・JSON を直接書き換える・元に戻す・保存したときだけシーンへ・`effecteditor.*`） |
| `docs/design/animation.md` | アニメーション（C# から名前で流す・姿勢を写して混ぜる・上半身・`BoneAttachment`・`.anim.json` のイベントは見た目と音だけ・Inspector で止めたまま姿勢を見る） |
| `docs/design/audio.md` | 音（ファイルの名前で呼ぶ・`.sound.json`・距離と左右・時間は音ごとに選ぶ・`AudioSource` と C# の `Audio.Play`・`Music` は曲をつなぐ・音量のグループ・Audio パネル） |
| `docs/design/games.md` | ゲームのフォルダ（1つの exe が `Games/<名前>/` を開く・`-game`・File の新しいゲーム／ゲームを開く・C# は開くときにビルド・`game.*`） |
| `docs/design/scenes.md` | ゲームシーン（名前で開く・`Scene.Load` と暗転・シーンをまたぐ `GameState`・再生したまま移って停止で戻る・起動シーンの `game.json`・File / Scene メニューと保存の確認） |
| `docs/design/game_flow.md` | ゲームの流れ（Game Flow Editor・シーンを箱・出口の名前の線・C# の `Scene.Exit`・どこからでも・値の宣言と初期値・すぐ保存） |

## ハマりどころ（どこでも）
- Windows.h の `min` / `max` マクロ: `(std::min)(a, b)` と書く。
- 新しいソースは `.vcxproj` と `.vcxproj.filters` の両方に足す（UTF-8 BOM・CRLF）。
- このPCに Python は無い。スクリプトは PowerShell で。
- PowerShell の文字列ではバッククォートが特別な記号になる。Markdown を書き換えるときは PowerShell の置き換えを使わない。

## ビルドと確認
```
"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
```
- 構成は Debug / Development / Release。Debug だけ ImGui あり。**今は Sandbox が動けばよい**（ユーザーの方針）。ソリューションに入っているのはエンジン・DirectXTex・Convoy・EwanEditor で、3つの構成とも全部ビルドが通る状態を保つ（CI がソリューション全体をビルドするため）。
- **挙動を変えたら自動テスト**: `Games/Sandbox` で `EwanEditor.exe -game Sandbox -test resources/tests`（Debug / Development。exe は `generated/outputs/EwanEditor/<構成>/`）。終了コード 0 ＝全部通った。結果は `logs/test.json`。新しく作った挙動には台本を1本足す（`docs/design/tests.md`）。
- **作業の最後の確認は起動テスト**: `Games/Sandbox` で `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`。終了コード 0 ＝「問題」が 0。絵は PNG を読んで見る（ゲームの最終の絵。ImGui は写らない）。PowerShell から待つときは `Start-Process -PassThru` の `WaitForExit()`（`-Wait` は C# の入れ替えが起こした `dotnet` の常駐まで待って戻らない）。
- **動いている最中の確認は窓口から**（`node project/tools/ewan/ewanctl.mjs <命令>`、MCP なら `ewan_call` / `ewan_screenshot`）。入力は `input.press`（OS を通さないのでユーザーの操作と混ざらない）、待つのは `frame.wait`、終わるのは `quit`。命令の一覧は `docs/design/remote_console.md`。
- **エディタの見た目は `screenshot {"editor": true}`**（ImGui のパネルも入る）。パネルは `editor.focus`、選ぶのは `editor.select`。操作も窓口の命令で（`entity.parent` など）。ImGui はマウスで自動操作しない。
- スキニングを試すのは `Games/Sandbox` の `robot` シーン（計算で作った人形）。本物のモデルで試すときは、ThrustLimit の glb を Sandbox に**一時的に**写してシーンに足し、終わったら戻す（リポジトリに入れない）。
- ログはゲームのフォルダの `logs/`（`[ECS]` `[Input]` `[Script]` `[Remote]` で始まる行がエンジンの報告、`[Problem]` が直してほしい物）。
- **見た目と操作の確認はビルドで終わらせない。** 起動して落ちないこと・ログに警告が無いこと・窓口で動かして撮った絵までは自分で見る。手触り（操作の気持ちよさ）はユーザーに頼む。OS へのキー送信はしない（ユーザーの操作と混ざる）。ImGui をマウスで自動操作しない（ドックが崩れて imgui.ini に残る）。
- CI（`.github/workflows`）はソリューション全体を3つの構成でビルドし（.NET 10 を入れてから）、Development では `-warp` で起動テストと `-test resources/tests` を流す。動くのは master への push・master への PR・手動（Actions のタブ）。作業用のブランチは PR を開くと動く。

## 進め方
- ユーザーは**エンジンの設計を理解したい。** 大事な設計判断は、作りながらと終わりに「何を・なぜ」を説明する。
- 決めることが複数あるときは、まとめて聞く（おすすめを先頭に）。
- コミットは頼まれたときだけ。
- **コードは基本、ユーザーが自分で書く（2026-11-13 にユーザーと決めた）。** 「〇〇を実装したい」と言われたら、Claude はコードを直接書き換えず、**実装の手順書（Markdown）を作る**。
  - **手順書はリポジトリに入れない。** そのセッションのスクラッチパッドのフォルダに `<名前>.md` で作り（例 `impl_shadow_color.md`）、セッションから開けるように完全なパスで示す。
  - 中身は「何を・なぜ（設計の要点）」→「変えるファイルと場所（ファイル名・関数名・どの行の前後か）」→「書くコード（そのまま貼れる形。足す所・置き換える所が分かるように）」→「軽い解説」→「確かめ方（ビルド・自動テスト・起動テスト・窓口で見る物）」。手引き（`docs/guide/`）・設計文書・CLAUDE.md の直しが要るなら、それも手順に入れる。
  - 書く前の調べ（コードを読む・設計を決める・ユーザーに聞く）はいつもどおり Claude がする。ユーザーが書き終えたら、頼まれればビルド・テスト・見直しを Claude がする。
  - **ユーザーが「今回は実装まで任せる」とはっきり言ったときだけ**、Claude が自分で実装する（その回だけ。次の依頼はまた手順書から）。「〇〇を実装したい」「作って」だけなら手順書。迷ったら聞く。

## これからと、決めていないこと
- **2026-10-29 の作り替え（参考記事と照らした12項目）は全部入った**（2026-10-30 に CI が4つとも通り、master に入れた）。2026-10-30 にユーザーが Sandbox の画面で確認済み（移動・ジャンプ・インスペクタ・回転）。2フレーム同時に積むための後始末も済んだ（2026-10-30）。
- 2026-10-30: 外からの操作の窓口・絵の取り込み・起動テストが入った（`docs/design/remote_console.md`）。
- 2026-10-30: 当たり判定（`Collider` 部品と `Collision` システム、C# の `OnHit*`）が入った（`docs/design/collision.md`）。形を線で見る `ColliderGizmo` も。ThrustLimit に向けて次は機体の JSON。
- ThrustLimit をソリューションに戻すときは、止まっている3か所を直す: `FieldLimitRing.cpp` の `min`（`(std::min)` に）、`ExplosionEffect.cpp`・`SparkEffect.cpp` でパーティクルの寿命を秒で渡している所（フレーム数に直す。`0.5f` のままだと0フレームになる）。
- 新しいコードを `GetInstance()` から `EngineContext` へ少しずつ寄せる。公開ヘッダから DX12 を外す（Pimpl）のは、触るついでに。
- ECS・描画・C# の設計文書（`docs/design/`）はまだ無い。今はフォルダの CLAUDE.md が約束を持っている。その仕組みを次に大きく触るときに書く。
- 2026-10-30: プレハブと C# からの生成・削除が入った（`docs/design/prefab.md`）。
- 2026-10-30: 画面の 2D（`UIRect`・`Image`・`Label` と `UI` システム）が入った（`docs/design/ui.md`）。エンジンの既定のフォントは Noto Sans JP（ライセンスの本文は `EwanEngine/resources/fonts/OFL.txt`。配布するときはフォントと一緒に入れる）。
- 2026-10-30: エディタを Hierarchy・Inspector・Assets の3枚に分けた（`docs/design/editor.md`）。
- 2026-10-30: 操作の流れの自動テスト（`-test`、`resources/tests/*.json`）が入った（`docs/design/tests.md`）。
- 2026-10-30: CI を直した（.NET 10、PR・手動でも動く、WARP で起動テストと自動テスト）。`-warp` を足した。
- 2026-10-31: Tab で Game / Debug ビュー（自由なカメラ）、Debug ビューでクリックで選ぶ（三角形に当てる）・ギズモ（ImGuizmo、`project/externals/ImGuizmo/`）・向きを示す立方体。元に戻す / やり直す（Ctrl+Z / Ctrl+Y、`ECS/EditorHistory`）。
- ThrustLimit（機体の JSON）はいったん置いておく。
- 2026-10-31: プロシージャルな空（`Sky`）とレイトレの影（`DirectionalLight.shadows`）が入った（`docs/design/sky_and_shadows.md`）。
- 2026-11-01: 時間を「固定の刻み＋DeltaTime」にした（前は 60fps 基準の整数フレームで dt を使わない決まりだった。ユーザーと決めた）。秒とフレームの両方で書ける・スロー・ヒットストップ（`docs/design/time.md`）。
- 2026-11-01: エディタの再生・一時停止・コマ送り・停止・持ち帰り（`ECS/PlayMode`。TomoEngine を参考に）。Debug は止まって始まる（ユーザーと決めた）。再生中は保存しない。
- 2026-11-01: 描画を HDR＋PBR にした（`docs/design/rendering.md`）。ECS の物は `Pbr` で描き、旧 API のゲームは Phong のまま（ユーザーと決めた）。映り込みは空を焼いて使う（レイトレの映り込みはしない、と決めた）。
- 2026-11-01: ゲームシーン（`docs/design/scenes.md`）。シーンは名前（ファイル名）で呼ぶ・C# の `Scene.Load`・シーンをまたぐ値は `GameState`（値だけ）・ルールは C# を付けた空のエンティティ・再生したまま移って停止で再生前のシーンへ・起動シーンは `game.json`（エディタは前回のシーン）・メニューバーの File / Scene と保存の確認（ユーザーと決めた）。足して読む（Additive）はまだ作らない。
- 2026-11-03: エフェクトの土台（`docs/design/effects.md`）。手本は Effekseer のノードの木・時間はフレーム基本・値は固定／範囲／始め→終わり／カーブ・大量の粒だけ GPU・ヒットストップで止まる（例外も書ける）・C# から名前で一発／置きっぱなし・編集は専用の窓＋自分のプレビュー（ユーザーと決めた）。今あるのは CPU の Sprite・Ring・Model・Ribbon と見た目の項目（UV の流れ・パラパラ漫画・ディゾルブ・縁の光）。同日、エフェクトエディタの窓も入った（`docs/design/effect_editor.md`。開き方はメニューの Effect・保存したときだけシーンへ映す・カーブはグラフで点をドラッグ・プレビューは暗い背景＋床のグリッド、をユーザーと決めた）。
- 2026-11-06: 攻撃のデータの見本（`docs/guide/18_action.md`）。攻撃ごとの違いは `resources/moves/*.moves.json`、流す仕組みは C#（`MoveRunner`・`Health`）。**まだゲーム側の C# に置いている**（エンジンへ移すかは、何本か作ってから決める。ユーザーと決めた）。
- 2026-11-07: アクションの土台を4つ足した。C# の部品どうしを `GetComponent<T>` で直接呼ぶ・光線と範囲（`Physics`）と子を探す（`FindChild`）・AI の入力元（`SetInput`）・歩く物の体（`CharacterBody`。`docs/design/character.md`）。次は殴ってくる敵を1体作り、足りない物を見る。
- 2026-11-07: エディタで部品を付けると、要るシステムが `"systems"` の標準の順番の位置へ自動で入る（元に戻すと外れる）。手で書いたファイルで足りなければ、開くときに問題として報告する（ユーザーと決めた。`docs/design/scenes.md`）。
- 2026-11-08: エクスプローラーのファイルを Assets に落とすと `resources/` へ取り込む（拡張子で振り分け・同じ名前は上書き / 別の名前 / やめるを聞く・上書きしたモデルは読み直す。ユーザーと決めた。`docs/design/editor.md` の Assets）。
- 2026-11-09: コマンドパレット（P。再生中は Ctrl+Shift+P）とパネルの出し入れ（✕ で閉じる・Window メニュー・imgui.ini に覚える）。並べるのはパネルとエディタの命令、中身はなるべく窓口の命令を呼ぶ。一時停止は Ctrl+Shift+Space へ移した。TomoEngine と見比べてユーザーと決めた（`docs/design/editor.md`）。同日、パネルの配置のテンプレ（Window から保存・戻す。エンジンに1つ `resources/templates/editor_layout.ini`。imgui.ini の無いゲームもこれで始まる）。同日、Debug ビューでもゲームを操作できるようにした（キーとパッドはゲームへ。右ボタンで飛んでいる間だけカメラ。道具と「寄る」は W/E/R/F をやめてボタンに。ユーザーと決めた）。
- 2026-11-09: UI エディタを設計した（`docs/design/ui_editor.md`。TomoEngine と見比べてユーザーと決めた）。UI はエンティティのまま・編集は専用の UI パネル・置き方は Unity と同じ（伸びる・親子）・最初は「置き方と部品（ゲージ・9 スライス・ボタン）→ UI パネル」まで。動きと状態ごとの見た目はその後。同日 ①a（伸びる置き方と UI の親子。`ECS/UI/UILayout`）と ①b（ゲージの塗り・9 スライス・ボタンと C# の `OnUIAction`・四角の中の文字）を作った。同日 ②（UI パネル: UI だけを描いた絵の上で選ぶ・動かす・伸ばす・吸い付き・アンカーのプリセット・+ UI。`UIPreview`・`UIEdit`）も作った。残りは ③（状態ごとの見た目・タイムライン・値をつなぐ など）。
- 2026-11-10: UI エディタの ③（状態ごとの見た目と動き）を設計した（`docs/design/ui_editor.md` の「③」。TomoEngine と見比べてユーザーと決めた）。状態は違う値だけ書いて自動で補間・動きは `.uimotion.json` を名前で呼ぶ・C# と show / hide / 状態で自動で流す・UI パネルの下のタイムライン＋録画。保存してある値は書き換えず「見た目の上書き」に重ねる。同日 ③a（`UIStates`・`UIRect.scale` / `opacity`・UI パネルの「状態」の欄・C# の `SetUIState`）を作った。同日 ③b（`.uimotion.json`・`UIMotion`・C# の `PlayUIMotion` / `ShowUI` / `HideUI`）・③c（UI パネルの下のタイムライン＋録画。`UIMotionEditor`）・③d（パッド・キーで選ぶ。`UISystem::focus`・`selectFirst`・C# の `FocusUI`）も作った。台本の間は UI が OS のマウス・キーを読まない。残りは「その後」（値をつなぐ・3D の上の UI など）。
- 2026-11-11: カメラを設計した（`docs/design/camera.md`。TomoEngine と見比べてユーザーと決めた）。カメラに `CameraFollow` を付けて相手を名前で追う・回すのは相手の `InputCommand` の `Look`・最初は追従＋回す＋壁で寄る・揺れ・切り替え＋ブレンド・止めている間も追った位置を見せる。同日、全部作った（`ECS/CameraRig`。見本のシーン `camera`・台本 `camera_follow`・手引き 20 章）。
- 2026-11-11: Debug 版を配る形にした（`project/tools/package/package.mjs`。exe/ にそのまま動く物と .NET を同梱・project/ に git に入っているソース）。C# は csproj が無くても作ってある dll を読み、dotnet の無い PC では作り直さない・D3D12 の検査で止めるのはデバッガのときだけ・GPU 側の検査は `-gpuvalidation`（ユーザーと決めた）。同日、エディタの File →「配布物を作る...」の窓（`Debug/PackageWindow`。中身は package.mjs を呼ぶだけ）。2026-11-12: その窓でタイトルバーの文字（game.json の `"title"`）を決める・今のパネルの配置（imgui.ini）を配布物に入れる（`--layout`）。
- 2026-11-14: 台本は全部 `"scene"` を書く形にした（起動シーンに左右されない。`-scene` を付けたときもそのシーンへ戻す）。
- 2026-11-16: ゲームの流れ（Game Flow Editor。メニューバーの Game）。シーンを箱・出口の名前の線で描き、C# は `Scene.Exit("clear")` で行き先を知らない・シーンをまたぐ値を宣言する（初期値・書き間違いの報告）・ノードはシーンだけ・セーブは後で。サムザップの Spica.Navigation を参考にユーザーと決めた（`docs/design/game_flow.md`）。
- 2026-11-16: 霧（`Fog` 部品。距離＋高さ・物のシェーダの最後で掛ける・色は決めた色か空の色。ユーザーと決めた。`docs/design/rendering.md`）。
- 2026-11-14: 輪郭線（インバーテッドハル。パイプライン `Outline`・Material の `outlineWidth`）とトゥーンの網点・ハッチング（画面に貼り付く・段ごとに `toonBandFills`）。ユーザーと決めた。`docs/design/rendering.md`。
- 2026-11-14: MeshRenderer の `shading` で描き方を選ぶ（pbr / toon / phong / unlit。値は Material・描き方ごとに別のシェーダとパイプライン・共通は `shaders/Lighting.hlsli`。ユーザーと決めた。`docs/design/rendering.md`）。
- 2026-11-08: コライダーを分かりやすくした（ユーザーが練習で気づいた3つ）。選んだ物の形はいつも線で出る・止めている間も形を作る・隠れた所は薄く透ける／レイヤーと当たる相手はシーンとプレハブにある名前から選ぶ（表のファイルは作らない）／エディタで付けた Collider は押し離す形で始め、CharacterBody は床にならない相手と足元のずれを Inspector で知らせる（ユーザーと決めた。`docs/design/collision.md`・`character.md`）。
- 2026-11-06: アニメーション（`docs/design/animation.md`）。C# が名前で言う（状態の表は作らない）・なめらかな切り替え・上半身・骨に物を付ける・イベントは見た目と音だけで C# へ知らせない・Inspector で止めたまま姿勢を見る（ユーザーと決めた）。
- 2026-11-04: 音（`docs/design/audio.md`）。ファイルの名前で呼び、必要な音だけ設定を書く・距離と左右まで（ドップラーと反響は無し）・既定はゲームの時間に従わない・BGM はシーンをまたぐ・グループ・エディタの試聴（ユーザーと決めた）。
- 2026-11-04: GPU の粒（`docs/design/effects.md` の「GPU の粒」）。ノードに `"simulation": "gpu"`。全部の粒を1つのプールでコンピュートシェーダが動かす・生きている粒だけ描く（ExecuteIndirect）・半透明は距離の箱で並べる・`forces`（空気の抵抗・風・渦・カールノイズ・床）・モデルの表面から出す。約 10 万粒で Development は 60 FPS のまま。
- 2026-11-03: ImGui を日本語にした。操作の言葉（メニューの中身・ボタン・説明・欄の名前）は日本語、データの名前（部品・JSON のキー）とパネルの名前・ログは英語、フォントは全部 Noto Sans JP（ユーザーと決めた。`docs/design/editor.md` の「画面の言葉」）。
- 2026-11-03: ゲームの作り方の手引き（`docs/guide/`）。Markdown が正で、そこから HTML を作る（ユーザーと決めた）。エディタのメニューの Help から章を開ける。
- 2026-11-03: ゲームのフォルダ（`docs/design/games.md`）。1つの exe（`EwanEditor`）が `Games/<名前>/` を開く・新しいゲームはエディタの File と窓口の `game.new` で作る（ユーザーと決めた。TomoEngine と見比べて）。`project/Sandbox` は `Games/Sandbox` へ移し、`Sandbox.vcxproj` は無くした。
- 決めていない: 部品の中身の持ち方（今は AoS。速さが要れば SoA へ）。
- 参考にしている設計: Zenn の ShozoTanaka「DirectX 12 ゲームエンジン 設計編／実装編」。ただしデータ駆動・スクリプト・エディタは扱っていないので、そこはここで決めたもの。
