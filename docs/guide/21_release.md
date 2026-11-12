# ゲームを配る（exe/ と project/）

（2026-11-12 時点。エディタの窓からも作れる・タイトルバーの文字・パネルの配置）

作ったゲームを、ほかの人の PC で動かしてもらう・ビルドしてもらうための形を、1つの命令で作る。

## エディタから作る
メニューの **File →「配布物を作る...」**（コマンドパレットなら「配布物を作る」）。
- **タイトルバーの文字**: 窓の上に出る文字。書いて **決める** で game.json の `"title"` に書き、今の窓にもすぐ出る。配布物にもそのまま入る。
- **今のパネルの配置を入れる**（既定で入）: 今のパネルの並び・開いているか・文字の大きさ（ゲームのフォルダの `imgui.ini`）を配布物に写す。配った先のエディタがこの配置で開く。Effect Editor を開いていれば、そのエフェクトを開いた形で始まる。入れないとエンジンのテンプレの配置で始まる。Release はエディタが無いので入れない。
- ゲームと構成（Debug / Development / Release）を選び、入れる物にチェックして **作る**。数十秒〜数分。流れは窓の下に出る。
- **先にビルドする**: その構成の EwanEditor をビルドしてから作る。いま動いているエディタと同じ構成は選べない（exe を使っているため。Visual Studio でビルドしておく）。
- 黄色の「コミットしていない変更が N 個」は、**その変更が入らない**という知らせ。入れたいならコミットしてから作る。
- できたら **フォルダを開く** で `generated/package/<ゲーム>_<構成>/`、**起動テストの絵** でできた exe の最初の絵。
- **やめる** で止める（ビルドと起動テストも止まる）。出力のフォルダは途中のままになるので、もう一度作る。
- 中でしていることは下の命令と同じ。

## 命令で作る
```bash
node project/tools/package/package.mjs --game Sandbox --config Debug
```
先に、その構成（Debug など）で EwanEditor をビルドしておく。出力は `generated/package/<ゲーム>_<構成>/`。
```
exe/        そのまま動く（EwanEditor.exe を起動する）
  EwanEditor.exe, dxcompiler.dll, dxil.dll, nethost.dll
  scripts/        エンジンの C#
  game_scripts/   ゲームの C#（作ってある dll）
  dotnet/         .NET の実行環境（遊ぶ PC に .NET を入れなくてよい）
  EwanEngine/     シェーダ・フォントなど
  Games/<ゲーム>/  game.json と resources/
project/    ビルドできるソース（git に入っている物だけ）
package_smoke.png   起動テストの絵
```
- **素材とソースは git に入っている物だけ。** コミットしていない変更は入らない（命令が注意を出す）。ログ・パネルの配置（imgui.ini）・Live++・`generated/` は入らない。旧いゲーム（ThrustLimit・Convoy）も入れず、ソリューションから Convoy の行を消す（約 250 MB → 約 135 MB）。
- 最後に、**PC の .NET SDK を見えなくして** `exe/` を起動テストする（同梱の .NET で C# が読めるか・問題が 0 か）。落ちたら命令が失敗する。
- `--layout` で今のパネルの配置（imgui.ini）を入れる。`--pdb` で pdb も入れる（落ちたときの調べ物用。exe の pdb は約 180 MB）。`--no-project` で exe/ だけ。`--out <フォルダ>` で出力先。

## 渡すとき（zip にする前に）
- ReadMe を足す（要る物・操作・ビルドの仕方）。書いておくとよいこと:
  - **動かす**: Windows 10/11・D3D12 の GPU（無ければ自動でソフトウェアで描くが遅い）。`exe/EwanEditor.exe` を起動。Debug 版は止まって始まるので、再生ボタンを押す。
  - **ビルドする**: Visual Studio 2026（ツールセット v145）・.NET 10 SDK。`project/project/DirectXGameCG.slnx` を開いて EwanEditor をビルド。exe は `project/generated/outputs/EwanEditor/<構成>/`。
  - 初めて起動すると、署名の無い exe なので「Windows によって PC が保護されました」が出る（詳細情報 → 実行）。zip は展開する前に、プロパティの「ブロックの解除」。
  - 展開先は書き込めるフォルダ（デスクトップなど。ログとパネルの配置を書くため）。
- **配ってよい素材か**を確かめる（自分で作っていないモデル・音など）。フォントの Noto Sans JP は `EwanEngine/resources/fonts/OFL.txt`、.NET は `dotnet/LICENSE.txt` と `ThirdPartyNotices.txt` を一緒に入れてある。

## 配った PC で起きること
- C# は作ってある dll を読む（.cs と .csproj は入れていないので、作り直さない）。
- ゲームのフォルダに .csproj があっても、その PC に .NET SDK（`dotnet`）が無ければ作り直さずに、作ってある dll を使う。
- D3D12 の検査で止まるのは、デバッガが付いているときだけ（グラフィックス ツールを入れた PC でも、警告1つで落ちない）。重い GPU 側の検査は `-gpuvalidation` を付けたときだけ。
