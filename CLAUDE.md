# CG4 / EwanEngine

DirectX 12 の自作エンジン **EwanEngine** と、その上のゲームのリポジトリ。
今は **ECS＋データ駆動への作り替え中**（2026-10-30 に `ecs-overhaul` の作業を master に入れた）。

## 文書の置き方
- **`docs/guide/`（ゲームの作り方の手引き）**: エンジンを使ってゲームを作る人向け。**仕組みを足す・使い方を変えたら、同じ作業の中で手引きの章も直し**（無ければ章を足す。章の頭の日付も）、`node project/tools/guide/build.mjs` で HTML（`docs/guide/html/`。エディタのメニューの Help から開く）を作り直す。正は Markdown。付録の部品の一覧は `ECS/EditorLabels.cpp` から作る。
- **ここ（直下の CLAUDE.md）**: どこを触っても守る決まり・構成・索引・ビルドと確認・進め方・これから。
- **フォルダの CLAUDE.md**: そのフォルダの約束とハマりどころ（そのフォルダのファイルを読むときに読み込まれる）。
- **`docs/design/<仕組み>.md`**: 仕組みを1つ作ったら1本足す（なぜ要るか・形・決まり・使い方・気をつけること）。
- **`docs/history.md`**: いつ・何を入れ、ユーザーと何を決めたかの日付順の記録。仕組みを足したら1行足す（直下の「これから」には書かない）。
- **`docs/impl/`**: 実装の手順書（下の「進め方」）。
- **`docs/study/`**: エンジンリバース計画（本人がエンジンのコードを読んで理解し直す）。計画と進み具合は `README.md`、章ごとの答えの要点は `notes/`。「リバース計画の続き」と言われたらまずここを読む。
- 決まりを足すときは、いちばん狭い場所に書く。2か所に同じことを書かない（直下には1行と行き先だけ）。

## いつ何を読むか
| いつ | 読む物 |
|---|---|
| C++ を書く・直す前（手順書を作る前も） | `project/EwanEngine/CLAUDE.md`（書き方） |
| 部品・システムを足す・直す前 | `docs/design/ecs.md`（なぜ）→ `ECS/CLAUDE.md`（決まり） |
| GPU の物・シェーダ・パイプラインを触る前 | `docs/design/graphics.md`・`rendering.md` → `Graphics/CLAUDE.md` |
| C# の API・境目を足す前 | `docs/design/scripting.md` → `Scripting/CLAUDE.md` |
| C++ のスクリプトの仕組み・API を触る前 | `docs/design/scripting_cpp.md` → `Scripting/CLAUDE.md` |
| ある仕組みを触る前 | 下の「設計文書」の表から、その仕組みの1本 |
| 挙動を変えた後 | 下の「ビルドと確認」（自動テストと起動テスト。新しい挙動には台本を1本 `docs/design/tests.md`） |
| 仕組みを足した・使い方を変えた後 | `docs/guide/` の章を直して HTML を作り直す・`docs/history.md` に1行 |
| 前に何を決めたか知りたいとき | `docs/history.md`・`git log` |
| 「〇〇を実装したい」と言われたとき | 下の「進め方」（手順書を作る） |

## 目標
- エンジンは **ECS**。ゲームの中身は **シーンの JSON とスクリプト** で作る。スクリプトは C# から C++ へ移している途中（`docs/design/scripting_cpp.md`）。
- **ゲーム固有の振る舞いは `Games/<名前>/scripts/` の C++ に書く。エンジンの C++ には書かない。**
- 新しい仕組みは「データに名前で書けるか」を基準に作る（JSON に名前で書ける＝登録表に載る）。

## 崩してはいけない決まり
- **更新は固定の刻み、動く物は「毎秒の値 × DeltaTime」。** 刻みは `kFixedDeltaTime`（60Hz）、ゲームの時間は `world.Clock()`（C# は `Time`）。描画ごとの可変 dt にしない（同じ入力なら同じ結果を保つ）。時間は秒でもフレーム（1/60 秒）でも書ける。格闘の発生・硬直はフレーム、猶予や寿命は秒（`docs/design/time.md`）。
- **挙動の根拠は JSON の値（秒・フレーム）。** アニメーションの長さを根拠にしない。JSON の時間のキーは単位を名前に書く（`lifeSeconds`・`spinFrames`）。
- **AI も人も `InputCommand` だけを出す。** 動かす側は誰が入れたかを知らない。
- **ロジックを描画に依存させない。** Update → 部品の値 → Draw の一方向（`ECS/CLAUDE.md` の「MVC」）。
- **機体名・ゲーム名でコードを分岐させない。** 違いは名前をキーにした JSON に置く。エンジンの型の名前・コメント・エディタの説明にも特定のゲームの話を書かない（例に出してよいのは試し場の Sandbox だけ）。
- **構造の変更（消す・付け外し・読み直し）は予約して、更新の頭で実行する。**
- **GPU は最大2フレーム遅れて描いている。** GPU の物は `DeferDelete` / `ReleaseAfterGpu` / `FreeSrvIndex` で捨て、CPU が毎フレーム書くバッファは同じ場所に書かない（`Graphics/CLAUDE.md`）。
- **サブシステムを作る順・壊す順は `Framework/EngineContext.cpp` の表1つ。** 新しいコードは `EngineContext::Get()` から取る。
- 読み込む表は「ファイルが無ければ既定値で動く」。JSON のキーを打ち間違えても黙って既定値になるので、値を縛る確認を添える。
- 直してほしい物のログは `Log` ではなく `ReportProblem`（C# は `Debug.LogError`）。起動テストはこの数で落ちる。

## 構成
| 場所 | 中身 | 約束 |
|---|---|---|
| `project/EwanEngine/` | エンジン（静的ライブラリ）。メインループは `EwanEngine::Run(factory)`、ゲームは `IGame` を実装 | `EwanEngine/CLAUDE.md`（C++ の書き方） |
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
| `docs/design/ecs.md` | ECS の基本（4つの原則・1フレームの順番・システムの標準の順番・育て方の段階と今の位置） |
| `docs/design/graphics.md` | 描画の土台（2フレーム同時・GPU の物の捨て方・毎フレーム書くバッファ・パイプラインの表・バリア・作る順と壊す順） |
| `docs/design/scripting.md` | C# の組み込み（なぜ C#・境目は関数の表2枚・Behaviour と ScriptSystem・名前と番号で触る・入れ替え・例外） |
| `docs/design/scripting_cpp.md` | C++ スクリプト（ゲームごとの DLL・境目は同じ表2枚・`EW_FIELD`・入れ替えの順番・間違いで止まるのはその部品だけ・C# から移す順番） |
| `docs/design/remote_console.md` | 外からの操作の窓口（名前付きパイプ・MCP）・画面の取り込み・起動テスト（`-smoke`） |
| `docs/design/collision.md` | 当たり判定（`Collider` の形・`layer` と `hits`・押し離し・C# の `OnHitEnter` など） |
| `docs/design/character.md` | キャラの体（`CharacterBody`。重力・床・壁・坂・段差・`Move` と `SetVelocity`・Collision との受け持ち） |
| `docs/design/prefab.md` | プレハブ（ひな形・シーンに置くと違う所だけ保存・C# の `Instantiate` / `Destroy`・名前の付け直し） |
| `docs/design/ui.md` | 画面の 2D（`UIRect` と `Image` / `Label`・基準 1920x1080・フォント・3D の点に置く `worldAnchor`） |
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
| `docs/design/input_map_editor.md` | 入力の割り当てを直す（表は `InputMapLibrary` が1つにして配る・保存と書き換えですぐ効く・状態は名前で引き継ぐ・Input Map Editor・押して決める間はゲームへ渡さない） |

## ハマりどころ（どこでも）
- Windows.h の `min` / `max` マクロ: `(std::min)(a, b)` と書く。
- 新しいソースは `.vcxproj` と `.vcxproj.filters` の両方に足す（UTF-8 BOM・CRLF）。
- `project/externals/` の元のファイルは書き換えない（版を上げて入れ替えると直しが消える）。設定を変えたいときはエンジン側（`Common.props`・自分のファイル）で対応する。自分で足すファイルは置いてよい。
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
  - **手順書は `docs/impl/<名前>.md` で作る**（例 `docs/impl/shadow_color.md`。何回かに分けるときは `<名前>_1_<中身>.md`。2026-11-20 にユーザーと決めた。前はスクラッチパッド → `docs/` の直下に置いていた）。
  - 中身は「何を・なぜ（設計の要点）」→「変えるファイルと場所（ファイル名・関数名・どの行の前後か）」→「書くコード（そのまま貼れる形。足す所・置き換える所が分かるように）」→「軽い解説」→「確かめ方（ビルド・自動テスト・起動テスト・窓口で見る物）」。手引き（`docs/guide/`）・設計文書・CLAUDE.md の直しが要るなら、それも手順に入れる。
  - 書く前の調べ（コードを読む・設計を決める・ユーザーに聞く）はいつもどおり Claude がする。ユーザーが書き終えたら、頼まれればビルド・テスト・見直しを Claude がする。
  - **ユーザーが「今回は実装まで任せる」とはっきり言ったときだけ**、Claude が自分で実装する（その回だけ。次の依頼はまた手順書から）。「〇〇を実装したい」「作って」だけなら手順書。迷ったら聞く。

## これからと、決めていないこと
これまでに入れた物と決めたことの日付ごとの記録は `docs/history.md`（**仕組みを足したら、ここではなくそちらに1行足す**）。ここには今も効いている物だけを置く。
- 今: 2026-10-29 の作り替え（参考記事と照らした12項目）は全部入り、その上に窓口・当たり・プレハブ・UI・エディタ・カメラ・音・エフェクト・ゲームの流れなどを足してきた（`docs/history.md`）。
- 次: 殴ってくる敵を1体作り、足りない物を見る（2026-11-07）。攻撃のデータを流す仕組み（`MoveRunner`・`Health`）は**まだゲーム側の C#**。エンジンへ移すかは何本か作ってから決める。
- ThrustLimit（機体の JSON）はいったん置いておく。ソリューションに戻すときは、止まっている3か所を直す: `FieldLimitRing.cpp` の `min`（`(std::min)` に）、`ExplosionEffect.cpp`・`SparkEffect.cpp` でパーティクルの寿命を秒で渡している所（フレーム数に直す。`0.5f` のままだと0フレームになる）。
- 今後やる（手順書 `docs/impl/ui_font_scale.md`。2026-12-09）: UI の文字を拡大するとフォントを字の大きさごとに作り直して重い。① 拡大を √2 の段に丸めてフォントを作り端数は字の絵ごと縮める ② DirectWrite のフォントの形を使い回す。今はゲーム側で拡大の動きを避けている。
- 少しずつ: 新しいコードを `GetInstance()` から `EngineContext` へ寄せる。公開ヘッダから DX12 を外す（Pimpl）のは、触るついでに。
- まだ作らない: シーンを足して読む（Additive）・UI の「その後」（値をつなぐなど。3D の点に置く・付いていくだけは 2026-12-06 に入れた）・ゲームの流れのセーブ。
- 決めていない: 部品の中身の持ち方（今は AoS。速さが要れば SoA へ。育て方の段階は `docs/design/ecs.md`）。
- 参考にしている設計: Zenn の ShozoTanaka「DirectX 12 ゲームエンジン 設計編／実装編」。ただしデータ駆動・スクリプト・エディタは扱っていないので、そこはここで決めたもの。
