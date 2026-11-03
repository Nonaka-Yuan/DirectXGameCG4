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

## 気をつけること
- 初めて開くゲームは `dotnet build`（NuGet の復元も）で数十秒待つ。失敗したら `[Problem]` と `game_scripts/<ゲーム>/build.log`。
- エンジンの C#（`EwanEngine.Scripting`）を変えたら、各ゲームの C# は次に開くときにビルドし直される（dll の時刻で比べる）。
- `last_game.txt` は構成（Debug / Development / Release）ごとに別（exe の隣）。
- CI は `Games/Sandbox` だけを流している。ゲームを足して CI でも確かめたいときは、`.github/workflows/DevelopmentBuild.yml` に足す。
- 旧 API のゲーム（`project/Convoy`・`project/ThrustLimit`）は今までどおり自分の vcxproj を持つ。
