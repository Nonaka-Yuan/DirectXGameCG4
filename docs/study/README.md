# エンジンリバース計画

2026-11-18 開始。

## なぜやるか
EwanEngine はバイブコーディングで作ったので、作った本人がコードの中身を分かっていない。それを取り返す。

## ゴール
- **全体の流れを自分の言葉で説明できる。**
- **機能を足す・直すときに、どこを触ればいいか自分で分かる。**
- 「枝」（エフェクト・UI エディタなど）は、必要になったときに自分で読めればよい。1行残らず分かる必要はない。

## 進め方
- **1フレームを追う。** `WinMain` → `EwanEngine::Run()` から、呼ばれる順に読む。まず全体の地図を作り、そのあと芯を深く読む。
- 1章＝だいたい1セッション。流れはこう:
  1. Claude が「読む順番と見るところ」を案内する（全部を説明はしない）
  2. 自分で読む（分からない所はその場で聞く）
  3. **Claude が質問する。** 自分の言葉で答える。答えられなかった所はもう一度読む
  4. 答えられたら、下の表を「済」にし、`notes/<章>.md` に答えの要点を残す
- 設計文書（`docs/design/`）も AI が書いたもの。**「こうしたかった」が書いてあるだけで、正はコード。** 食い違いを見つけたらメモする。
- 「芯」をしっかり読む。芯の合計は1万行くらい。エンジン全体（約6.4万行）の大半は「枝」。

## 規模（2026-11-18）
| 場所 | 行数 | 芯か枝か |
|---|---|---|
| `Framework/` | 2,300 | 芯（メインループ・作る順） |
| `ECS/` の核（World・Registry・Entity・IComponent・ISystem・Systems・SceneSerializer など） | 約 3,000 | 芯 |
| `ECS/` の残り（エディタ・UI・エフェクト・当たり・音…） | 約 25,000 | 枝 |
| `Base/` `Graphics/` | 6,500 | 芯（DX12 の土台） |
| `2D/` `3D/` `shaders/` | 13,300 | 半分芯（描く物の作り方） |
| `Scripting/` | 3,300 | 芯（C# との境目） |
| 物理・アニメ・音・入力・数学・Debug | 約 9,800 | 枝 |

## 章
| # | 章 | 読む物 | 先に読む設計文書 | 状態 |
|---|---|---|---|---|
| 1 | 1フレームの地図 | `EwanEditor/main.cpp` → `Framework/Application.cpp`（`Run` の `while`）・`Framework/IGame.h`・`Base/FrameTimer` | `docs/design/ecs.md` の「1フレームの順番」 | |
| 2 | 作る順・壊す順 | `Framework/EngineContext.cpp`・`Base/WinApp`・`Base/Logger` | `docs/design/graphics.md` の「作る順と壊す順」 | |
| 3 | 時間と入力 | `Base/FrameTimer`・`ECS/GameClock.h`・`ECS/Input/`（`InputCommand`） | `docs/design/time.md` | |
| 4 | ECS の核 | `Framework/DataDrivenGame.cpp` → `ECS/World`・`Registry`・`Entity`・`IComponent`・`ISystem.h`・`BuiltinEcs`・`SceneSystems` | `docs/design/ecs.md` 全部 → `ECS/CLAUDE.md` | |
| 5 | 部品を1つ通しで追う | シーンの JSON → `ECS/SceneSerializer` → `Components` → `Systems.cpp` → `Graphics/RenderQueue.h` → 画面 | `docs/design/rendering.md` | |
| 6 | DX12 の土台 | `Base/GraphicsDevice`・`Graphics/FrameUploadRing`・`PerFrameBuffer`・`GraphicsPipeline`・`shaders/` の1本 | `docs/design/graphics.md` → `Graphics/CLAUDE.md` | |
| 7 | C# との境目 | `Scripting/ScriptHost`・`ScriptInterop.h`・`Scripting/Managed/`（`Interop.cs`・`Api.cs`・`Behaviour.cs`） | `docs/design/scripting.md` → `Scripting/CLAUDE.md` | |
| 8〜 | 枝（必要になったら） | 当たり・キャラの体・カメラ・アニメ・音・UI・エフェクト・プレハブ・エディタ・窓口 | それぞれの設計文書 | |

## 各章で答えられるようになる問い（Claude が聞く物の例）
### 1. 1フレームの地図
- 1回のループで `Update` は何回呼ばれる？ 0回や2回になるのはどんなとき？
- 絵は画面に出るまで、どんな順で何枚の絵を通る？
- ゲーム（`IGame`）とエンジンの境目はどこ？ ゲームは何を実装している？

### 2. 作る順・壊す順
- 壊す順が作る順の逆なのはなぜ？ 逆でないと何が起こる？
- `GetInstance()` と `EngineContext::Get()` は何が違う？ なぜ後者へ寄せている？

### 3. 時間と入力
- 描画ごとの可変 dt ではなく固定の刻みにしているのはなぜ？
- AI と人が同じ `InputCommand` を出すと何が嬉しい？

### 4. ECS の核
- エンティティは中身として何を持っている？ 部品はどこにしまわれている？
- JSON に書いた部品の「名前」から C++ の型にたどり着くのはどの仕組み？
- 更新の途中でエンティティを消さず、予約するのはなぜ？
- システムの順番はどこで決まる？

### 5. 部品を1つ通しで追う
- JSON のキーを打ち間違えたらどうなる？ どこで気づける？
- 描く物はどこで描画の列に積まれ、いつ GPU に送られる？

### 6. DX12 の土台
- 「2フレーム同時に描く」とはどういうこと？ フェンスは何を待っている？
- 使い終わったテクスチャをすぐ `Release` してはいけないのはなぜ？
- CPU が毎フレーム書くバッファを1つにすると何が壊れる？
- ルートシグネチャと PSO は何で、どこで作っている？

### 7. C# との境目
- C# から C++ の関数はどうやって呼ばれる？ 逆は？
- C# の側はエンティティを何で指している？ ポインタでないのはなぜ？
- スクリプトを書き換えたとき、何が起こって入れ替わる？

## 記録
| 日付 | 章 | 一言 |
|---|---|---|
| 2026-11-18 | — | 計画を立てた |
