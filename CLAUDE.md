# CG4 / EwanEngine

DirectX 12 の自作エンジン **EwanEngine** と、その上のゲームのリポジトリ。
今は **ECS＋データ駆動への作り替え中**（ブランチ `ecs-overhaul`）。

## 目標
- エンジンは **ECS**。ゲームの中身は **シーンの JSON と C# のスクリプト** で作る。
- **C++ を書くのは「エンジンに機能を足すとき」だけ。** ゲーム固有の振る舞いを C++ に書かない。
- 新しい仕組みは「データに名前で書けるか」を基準に作る（JSON に名前で書ける＝登録表に載る）。

## 崩してはいけない決まり
- **時間は 60fps 基準の整数フレーム。** 秒や dt を使わない。`Update` 1回＝1フレーム（`FrameTimer` で60Hz固定）。
- **挙動の根拠は JSON のフレーム数。** アニメーションの長さを根拠にしない。
- **AI も人も `InputCommand` だけを出す。** 動かす側は誰が入れたかを知らない。
- **ロジックを描画に依存させない**（下の「MVC の考え方」）。
- **機体名・ゲーム名でコードを分岐させない。** 違いは名前をキーにした JSON に置く。
- 読み込む表は「ファイルが無ければ既定値で動く」。JSON のキーを打ち間違えても黙って既定値になるので、値を縛る確認を添える。

## 構成
| 場所 | 中身 |
|---|---|
| `project/EwanEngine/` | エンジン（静的ライブラリ）。メインループは `EwanEngine::Run(factory)`、ゲームは `IGame` を実装 |
| `project/EwanEngine/ECS/` | ECS 本体・部品・システム・シーンの JSON・ImGui のエディタ |
| `project/EwanEngine/Scripting/` | C# の組み込み（C++ 側）と `Managed/`（C# 側の API） |
| `project/Sandbox/` | ECS 版の試し場。中身は `resources/` の JSON と `scripts/` の C# だけ |
| `project/ThrustLimit/`, `project/Convoy/` | 旧 API（WorldTransform / Model を直接使う）のゲーム。**Sandbox で固めてから移す。今は触らない** |
| `project/Common.props` | エンジンとゲームで揃える設定（/MT と USE_IMGUI など。食い違うと原因の見えないクラッシュ） |
| `generated/` | ビルドの出力（.gitignore 済み）。exe は `generated/outputs/<名前>/<構成>/` |

## ECS の約束（`project/EwanEngine/ECS/`）
- **エンティティ**は番号＋名前＋部品の入れ物。振る舞いは持たない。
- **部品は C++ の型ではなく `ComponentRegistry` の番号で見分ける**（C# の部品も同じ表）。C++ からは `entity.Get<T>()` でよい。
- 新しい部品・システムは `Register` を1回呼ぶ（エンジンの分は `BuiltinEcs.cpp`）。**static 初期化の自動登録はしない**（静的ライブラリでは使われない .obj がリンカに捨てられる）。
- 部品は **保存する値** と **`runtime`（実行時だけ・GPU の物）** を分ける。`runtime` はシステムが初めて触ったときに作る。
- `Inspect()` を書かなければ、`Save()` の JSON から編集欄が自動で出る（`JsonInspector`）。
- **システムの順番はシーンの JSON の `"systems"` に書く。** 動かすものは Transform より前（後だと1フレーム遅れる）。
- **消す・付け外し・読み直しは予約して、更新の頭で実行する。** 更新の頭は前のフレームの GPU の仕事が終わっている所で、ここ以外で GPU の物を捨てると落ちる。
- 登録されていない部品・システムは動かさないが、**保存では消さずに書き戻す。**
- シーンの JSON は並び順を保って読む（部品の並び＝Behaviour が呼ばれる順）。保存では小数を6桁に丸める。

### MVC の考え方を ECS で守る
| MVC | ECS |
|---|---|
| Model | 部品の保存する値 |
| Controller | システムの `Update`、C# の Behaviour、入力元 |
| View | システムの `Draw` と描画用の GPU の物 |

- 依存は **Update → 部品の値 → Draw** の一方向。**Update は描画を知らない。Draw は値を読むだけで書き換えない。**
- **今はみ出しているところ（直す予定）:** `TransformSystem::Update` が行列を GPU に送っている。`Transform` / `MeshRenderer` の `runtime` に GPU の物が入っている。いずれ GPU への転送は Draw 側、GPU の物は描画側の持ち物へ移す。

### 入力（`ECS/Input/`）
入力元（`PlayerInput`・将来の AI）は `InputCommand` の `source` に生の値を書くだけ → `InputCommand` システムが「押した瞬間・ダブルタップ・単押し確定」を作る → 使う側は名前で読む。判定を入力元から切り離してあるので、AI にも人間と同じ判定が掛かる。割り当てと猶予フレームは `resources/input/*.json`。

## C# スクリプトの約束（`project/EwanEngine/Scripting/`）
- .NET 10 を **hostfxr** で起動する（1プロセスに1回）。`nethost.dll` はスクリプトを使うときだけ `LoadLibrary` する（C# を使わないゲームは dll 無しで動く）。
- **C++ と C# の境目は関数の表2枚だけ。`ScriptInterop.h` と `Managed/Interop.cs` は1対1。片方だけ変えると壊れる。** 境目を渡るのは int / float / ポインタだけ。
- **境目を越えて例外を出さない。** C# の入口は全部 try で受ける。例外を出した Behaviour・システムは止めてログに出す。
- 主は **Unity 風の `Behaviour`（スクリプト＝部品）**。数が多い物やエンジン寄りの処理は `ScriptSystem`。どちらもシーンの JSON に名前で書く。Behaviour は `"systems"` の `"Behaviours"` の位置で回る。
- **保存されるのは public と `[SerializeField]` のフィールドだけ**（Unity と同じ）。それ以外はシーンの読み直し・入れ替えで消える。
- ゲームの C# は**捨てられる読み込み口**にバイト列から読む（dll を掴まない）。エンジンの API の dll は全体で1つを共有する（別に読むと型が別物になる）。
- **実行中の入れ替え**（Release 以外）: ゲームの `scripts/` の .cs を見張り、裏で `dotnet build` → `scripts/hot/` に出す → 更新の頭でシーンを JSON に写して差し替える。**エンジン側の C#（EwanEngine.Scripting）を変えたら起動し直す。**
- C# を使うゲームは vcxproj で `ScriptProject` を決めて `EwanEngine/Scripting/Scripting.targets` を読む（Sandbox.vcxproj が例）。

## ハマりどころ
- nlohmann の `value()` は**コピーを返す**。`x.value(...).items()` を範囲 for に直接書くと、消えた map を辿って落ちる。いったん変数に受ける。
- Windows.h の `min` / `max` マクロ: `(std::min)(a, b)` と書く。
- ImGui のフォントは日本語を持たない。パネルの表示は ASCII で（日本語のエラー文は化ける）。
- 新しいソースは `.vcxproj` と `.vcxproj.filters` の両方に足す（UTF-8 BOM・CRLF）。
- このPCに Python は無い。スクリプトは PowerShell で。

## ビルドと確認
```
"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:Sandbox /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
```
- 構成は Debug / Development / Release。Debug だけ ImGui あり。エンジンを変えたら ThrustLimit・Convoy もビルドが通るか見る。
- ログはゲームのフォルダの `logs/`（`[ECS]` `[Input]` `[Script]` で始まる行がエンジンの報告）。
- **見た目と操作の確認はビルドで終わらせない。** 起動して落ちないこと・ログに警告が無いことまでは自分で見る。キー入力が要る確認は手順を書いてユーザーに頼む（自動のキー送信はユーザーの操作と混ざる）。ImGui をマウスで自動操作しない（ドックが崩れて imgui.ini に残る）。
- CI（`.github/workflows`）はソリューション全体をビルドする。Sandbox は `dotnet` が要る。

## 進め方
- ユーザーは**エンジンの設計を理解したい。** 大事な設計判断は、作りながらと終わりに「何を・なぜ」を説明する。
- 決めることが複数あるときは、まとめて聞く（おすすめを先頭に）。
- コミットは頼まれたときだけ。

## これからと、決めていないこと
- 次の候補: ThrustLimit を ECS に移すための部品（当たり判定・アニメーション・機体の JSON）、MVC からはみ出している2点の修正。
- 決めていない: 部品の中身の持ち方（今は AoS。速さが要れば SoA へ）、複数ゲームを1つの exe で切り替えるランチャー。
- 参考にしている設計: Zenn の ShozoTanaka「DirectX 12 ゲームエンジン 設計編／実装編」。ただしデータ駆動・スクリプト・エディタは扱っていないので、そこはここで決めたもの。
