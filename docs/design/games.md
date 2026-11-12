# ゲームのフォルダ（1つの exe が `Games/<名前>/` を開く）

（2026-11-03 にユーザーと決めた）

## なぜ要るか
前は「ゲームごとに C++ のプロジェクト（`Sandbox.vcxproj` と `main.cpp`）」を作っていた。中身は JSON と C# だけなのに、
新しいゲームを始めるたびに vcxproj を写し、ソリューションに足し、C# のビルドの設定を書く必要があった。
ゲームを JSON と C# だけで作る（直下の CLAUDE.md の目標）なら、**exe はエンジンの1つでよく、ゲームは「フォルダ」でよい**。
Unity Hub のように、エディタがゲームのフォルダを開く形にした。

## 形
```
Games/<名前>/                 ← ゲーム1つ。ここに game.json があればゲームとして数える
  game.json                   ← 目印。title・startScene・description
  resources/                  ← シーン・プレハブ・エフェクト・入力・台本
  scripts/<名前>.Scripts.csproj と *.cs   ← C#。エンジンの C# を相対パスで参照する
project/EwanEditor/           ← exe（エディタ兼プレイヤー）。main.cpp は GameCatalog::Factory() を Run に渡すだけ
```

| 物 | 役目 |
|---|---|
| `Framework/GameCatalog` | `Games/` の一覧・開くゲームを選ぶ・新しいゲームを作る・窓口の命令 `game.*` |
| `Base/AssetPath` の `FindGamesFolder` | exe から上へ辿って `Games/` を探す（中に game.json を持つフォルダがある物だけ） |
| `Scripting/ScriptHost` | ゲームを開くときに、そのゲームの C# を `dotnet build` してから読む |
| `Framework/DataDrivenGame` | メニューの File →「新しいゲーム...」「ゲームを開く」（Debug だけ） |
| `EwanEngine/resources/templates/` | 新しいゲームの中身（`scene_basic.json`・`input_default.json`） |

## 決まり
- **開くゲーム**: `-game <名前>` ＞ 前回開いていたゲーム（exe の隣の `last_game.txt`）＞ 名前順で最初の1つ。
- **切り替え** は「選ぶ（`GameCatalog::Select`）→ `RequestRestartGame()`」。ゲーム（`DataDrivenGame`）を作り直すので、シーン・C#・エフェクトエディタは全部作り直しになる。メニューからは、エフェクトエディタ → シーンの順に保存の確認をしてから切り替える（窓口の `game.open` は聞かない）。
- **C# のビルド**: ゲームを開くとき、`scripts/<名前>.csproj` があれば `dotnet build` して exe の隣の `game_scripts/<ゲーム>/` に出し、そこから読む。dll がソースとエンジンの C#（`scripts/EwanEngine.Scripting.dll`）より新しければビルドしない。csproj が無ければ exe の隣の `scripts/<名前>.dll`（配布したときの形）。Debug の入れ替えの出力は `game_scripts/<ゲーム>/hot/`。
- 出力のフォルダを `games` にしない。**Windows ではフォルダの名前の大文字小文字を見分けない**ので、`Games/` と取り違える（2026-11-03 に、exe の隣の `games/` をゲームの置き場と思い込んで新しいゲームをそこに作った）。
- **新しいゲームの名前** は英字で始まる `A-Z a-z 0-9 _`（C# の名前空間にもなる）。作る物: game.json・`resources/scenes/main.json`（光・空・地面・カメラ）・`resources/input/default.json`・csproj・見本の `Spinner.cs`。
- C++ でゲーム固有の部品を足したくなったら、それはエンジンの機能として足す（ゲームごとの C++ のプロジェクトは作らない）。

## 使い方
- エディタ: **File → 新しいゲーム...**（名前を打って「作って開く」）、**File → ゲームを開く → 名前**。
- 窓口:
```bash
node project/tools/ewan/ewanctl.mjs game.list
node project/tools/ewan/ewanctl.mjs game.new '{"name":"MyGame","open":true}'
node project/tools/ewan/ewanctl.mjs game.open '{"name":"Sandbox"}'
```
- テスト・起動テストは、ゲームのフォルダで `-game <名前>` を付けて流す:
```bash
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
```

## 配る（2026-11-11）
ほかの人の PC で動かしてもらう形（`exe/` と `project/`）を `project/tools/package/package.mjs` が作る。使い方は手引きの 21 章。
- **`exe/` は exe の隣に `EwanEngine/`（shaders・resources）と `Games/<ゲーム>/` を置いた形。** exe は自分の隣から上へ辿って探すので、この形なら `exe/` の中だけで揃う。
- **ゲームの C# の読み方**（`ScriptHost::LoadGame`・`GameCatalog`）:
  - どの dll を読むか: ゲームの `scripts/<名前>.csproj` → 無ければ game.json の `"scripts"` → 無ければ exe の隣に `<ゲーム>.Scripts.dll` があればそれ。前は csproj からしか知れず、csproj を入れないと C# を1つも読まなかった（設計に書いた「配ったときの形」に入れなかった。2026-11-11 に気づいた）。
  - csproj が無ければ、exe の隣の `scripts/<名前>.dll` か `game_scripts/<ゲーム>/<名前>.dll`。
  - csproj があって作り直しが要るとき: その PC に `dotnet`（.NET SDK）が無ければ作り直さずに、作ってある dll を使う（問題にしない）。作り直しが失敗した（書き間違い）なら問題として出し、作ってある dll があればそれで動かし続ける。前は失敗すると C# を1つも読まなかった。
  - 比べる時刻に `scripts` フォルダ自身の時刻も入るので、zip を展開するとフォルダの時刻が新しくなり、作り直しが走る。配る形では csproj を入れないので起きない。
- **.NET の同梱**: exe の隣に `dotnet/`（`host/fxr/<版>/hostfxr.dll` と `shared/Microsoft.NETCore.App/<版>/`）があれば、エンジンはそこを .NET の場所として `get_hostfxr_path` と `hostfxr_initialize_for_runtime_config` に渡す（PC に入っている .NET より先）。どちらを使ったかと hostfxr の場所はログの `[Script] .NET:`。約 77 MB。ライセンスの文（`LICENSE.txt`・`ThirdPartyNotices.txt`）も一緒に写す。
- `project/` には旧 API のゲーム（`project/ThrustLimit`・`project/Convoy`）を入れず、`.slnx` から Convoy の行を消す（配る物には要らない。2026-11-12 にユーザーと決めた。外した project/ がソリューションごとビルドでき、できた exe が動くことを確かめた）。
- `package.mjs` は、素材とソースを git に入っている物だけ写し（`git ls-files` と `git archive`）、ゲームの C# をそのソースから作り直して入れ、最後に PATH から dotnet を外し DOTNET_ROOT を消して `exe/` を起動テストする（同梱の .NET を使ったか・C# を読めたか・問題が 0 か）。
- 作業フォルダで消してある（コミットしていない削除の）ファイルは入れず、注意を出す。思わぬ失敗も `[package] ERROR:` の1行で出す。
- `--build` で、先にその構成の EwanEditor をビルドする（MSBuild は vswhere で探す。出力は英語 `VSLANG=1033`）。
- **エディタの窓（File →「配布物を作る...」。`Debug/PackageWindow`）**: 作る仕組みは package.mjs の1か所に置き、窓は「選ぶ・押す・流れを見る・できた物を開く」だけ（同じ物を C++ に2つ書かない）。node を裏で走らせ、出力を窓に流す。
  - node は子ごとジョブ（`KILL_ON_JOB_CLOSE`）に入れる。「やめる」とエディタを閉じると、ビルドと起動テストの子まで止まる。
  - 動いているエディタと同じ構成は「先にビルドする」を選べない（exe を使っているのでリンクできない）。
  - コミットしていない変更の数を、作る前に見せる（`git status --porcelain`。入らない物があると知らせる）。
  - **タイトルバーの文字**は game.json の `"title"`（前から起動時にこれを窓に出していた）。窓の欄で書き換えると、今のゲームなら `SetWindowTitle`（`Framework/Application.h`）ですぐ映す。「ゲームを作り直す」でも変えた文字のまま。窓口は `package.title`。
  - **パネルの配置**: imgui.ini は git に入れない（人ごとの物）ので、そのままでは配布物に入らず、配った先はテンプレの配置で始まる。「今のパネルの配置を入れる」（`--layout`）で、作る直前に `ImGui::SaveIniSettingsToDisk` で今の配置を書き出し、package.mjs が起動テストの後（起動テストは自分の imgui.ini を消すので）に `exe/Games/<ゲーム>/imgui.ini` へ写す。Effect Editor のような「窓を出すかを自分で決める窓」は、開いているかも imgui.ini に覚えさせる（Effect Editor は `[EwanEffectEditor]`。2026-11-12 に配布物で出ないと分かって足した）。imgui.ini を手で書き換える仕組みは作らない（エディタで並べたまま入れるのがいちばん確か）。
  - 起動テストは窓口の名前を `ewanengine_package_smoke` にする（エディタの窓口とぶつからないように）。
  - リポジトリの中の exe（package.mjs と node がある）でだけ使える。配った exe では「使えません」と出す。
  - 窓口の命令 `package.show` / `package.run` / `package.status` / `package.cancel`（`docs/design/remote_console.md`）。
- 確かめたのは Debug だけ（2026-11-11）。Release も `--config Release` で作れる形にしてあるが、Release の exe/ で起動テストを通したことはまだ無い。

## 気をつけること
- 初めて開くゲームは `dotnet build`（NuGet の復元も）で数十秒待つ。失敗したら `[Problem]` と `game_scripts/<ゲーム>/build.log`。
- エンジンの C#（`EwanEngine.Scripting`）を変えたら、各ゲームの C# は次に開くときにビルドし直される（dll の時刻で比べる）。
- `last_game.txt` は構成（Debug / Development / Release）ごとに別（exe の隣）。
- CI は `Games/Sandbox` だけを流している。ゲームを足して CI でも確かめたいときは、`.github/workflows/DevelopmentBuild.yml` に足す。
- 旧 API のゲーム（`project/Convoy`・`project/ThrustLimit`）は今までどおり自分の vcxproj を持つ。
