# ゲームシーン（名前で開く・切り替え・シーンをまたぐ値・エディタのメニュー）

ゲームは複数のシーン（タイトル・ステージ・リザルト…）でできている。シーンは `resources/scenes/` の JSON 1本で、**名前（ファイル名）で呼ぶ**。
C# から `Scene.Load("stage1")` で切り替え、シーンをまたいで残したい値は `GameState` に置く。エディタでは画面の上の **File / Scene** メニューから開く。
行き先を C# に書かずに **出口の名前** で移るなら、ゲームの流れ（`Scene.Exit("clear")`・Game Flow Editor）を使う（`docs/design/game_flow.md`）。

Unity・Unreal・TomoEngine と照らして決めた（2026-11-01、ユーザーと決めた）。

| | Unity | Unreal | TomoEngine | ここ |
|---|---|---|---|---|
| シーンの単位 | `.unity` 1つ | Level（`.umap`） | `.scene.json`（C++ のシーンも併用） | `resources/scenes/*.json` 1つ |
| 呼び方 | 名前か Build Settings の番号 | レベル名 | ファイル名（キー） | **ファイル名**（フォルダは含めない） |
| またぐ値 | `DontDestroyOnLoad` / static | `GameInstance` | シーン部品・進み具合 | **`GameState`（値だけ）** |
| シーンのルール | GameManager を置く | `GameMode` | シーン部品 | **C# を付けた空のエンティティ** |
| 再生中に移って停止 | 再生前のシーンへ | — | Play を終える | **再生前のシーンへ** |

## システムの一覧（`"systems"`）と部品を合わせる（`ECS/SceneSystems`）
部品を付けても、処理するシステムが一覧に無いと動かない。気づきにくいので、エンジンが合わせる（2026-11-07、ユーザーと決めた）。
- **部品に要るシステムは登録に書く**: `Register<ColliderComponent>("Collider", { "Collision" })`。C# の部品は全部 `Behaviours`。
- **エディタの変更なら自動で足す。** 履歴が動いた更新の終わりに、足りないシステムを足す（Inspector・ドラッグ・プレハブ・窓口の `entity.add` も全部履歴に載るので、1か所で済む。消す予約を実行した後に見るのは、作った物を元に戻すとその更新の終わりまで残っているため）。足した物はシーンの変更として保存される。
- **位置は標準の順番の表**（`SceneSystems.cpp`）で決める。表で後に来る最初のシステムの前に入れる。順番を間違えると動きがおかしくなる（`PlayerInput` は `InputCommand` より前）ので、末尾に足すだけにはしない。
- **元に戻すと外れる。** 自動で足した物は覚えておき、使う部品が無くなったら外す。手で書いたシステムは外さない。
- **手で書いたファイルは直さず、開くときに問題として報告する**（`[ECS] ...: Bot has PlayerInput, but "systems" has no "PlayerInput"`）。`"systems"` に書いてある物だけが動く、という分かりやすさを残すため。
- C# の `ScriptSystem` は部品に結びつかず、表にも無いので、今までどおり手で書く。自動で足すときも、その位置は動かさない。
- 再生中に C# の `Instantiate` で出した物は見ない（履歴に載らず、開くときの確認も通らない）。

## 形

```
C# の Scene.Load("room2") ─┐
エディタの Scene メニュー ──┼─▶ SceneFlow ──▶ SceneManager.Change(new EcsScene(path), FadeTransition)
窓口の scene.open ─────────┘     │                  覆い切ったら古いシーンを外し、新しいシーンを入れる
                                 │                  外したシーンは GPU が使い終わってから壊す
                                 ├─ 起動するシーンを決める（Start）
                                 ├─ 最近開いたシーン・前回のシーン（editor_scenes.json）
                                 └─ 再生の戻り先（PlayOrigin）を次のシーンへ受け渡す
```

| 物 | 役 |
|---|---|
| `ECS/SceneCatalog` | `resources/scenes/` の一覧（中のフォルダも）・名前 → パス・新しい名前の確認。**覚えない（毎回フォルダを見る）** |
| `ECS/SceneFlow` | 切り替え役（`DataDrivenGame` が1つ持つ。`SceneFlow::Active()` で C# と窓口から取る） |
| `ECS/GameState` | シーンをまたいで残る値の表（キー → 数・文字・真偽） |
| `ECS/PlayMode` の `PlayOrigin` | 停止の戻り先（再生を始めたシーンのパス・World の写し・時間・GameState・元に戻すの履歴） |
| `ECS/SceneMenu` | メニューバーの File / Scene と、その窓（保存の確認・新しいシーン・別名で保存・開く） |
| `Scene/FadeTransition` | 暗転（Out 12 フレームで覆う → 読む → In 12 フレームで明ける） |
| `EwanEngine/resources/templates/scene_basic.json` | 新しいシーンの中身（ライト・空・カメラ・地面と、いつものシステム） |
| ゲームの `game.json`（`Games/<名前>/` の直下） | `startScene`（起動するシーンの名前）・`title`・`description` |

## 決まり

- **シーンを切り替えるたびに `EcsScene` を作り直す**（同じ EcsScene の中で読み直さない）。遷移の演出と Push / Pop は `SceneManager` の物をそのまま使い、外したシーンの GPU の物は2フレーム待ってから捨てられる。
- **名前は重ねない。** 別のフォルダに同じ名前があると、どちらも名前では開けない（起動したときに問題として報告。メニューでは灰色）。
- 名前を変える・消すはエディタではやらない。名前は `Scene.Load("...")` が呼ぶキーなので、変えると呼んでいる所が黙って壊れる（TomoEngine に削除が無いのと同じ理由）。
- 切り替えは予約。今の更新は最後まで回り、暗転の覆いが切れたところで次のシーンを読む。切り替えの途中にもう一度頼むと断る（`false`・問題として報告）。
- **起動するシーン**: `-scene`（名前かパス）＞ Debug を手で起動したときは前回最後に開いたシーン ＞ `game.json` の `startScene` ＞ `DataDrivenGame::Desc::startScene`。
  エディタは作業の続きから、ゲームは決めたシーンから（Unreal の Editor Startup Map と Game Default Map の分け方）。起動テストと自動テストは前回のシーンを使わず、記録も書かない。
- `game.json` は無くても動く。あるのに壊れている・知らないキー・`startScene` が文字でない・そのシーンが無いときは、起動したときに問題として報告する。

## シーンをまたぐ値（`GameState`）

- **物ではなく値だけを残す。** 物（エンティティ）を残すと、どの World に居るのか・保存するのか・停止で戻すのかが決まらないため（Unity の `DontDestroyOnLoad` はこれで混乱しやすい）。
- C# の static は、スクリプトの入れ替えで消える。GameState は消えない（消えるのはゲームの作り直しと `Clear` だけ）。
- **エディタで再生を始めたときに写し、停止で戻す**（再生中に増えた点数が次の再生に持ち越されない）。
- 中身は JSON の値。C# からは `GetInt` / `SetInt` / `GetFloat` / `GetString` / `GetBool` / `Has` / `Remove` / `Clear`。型が違えば既定値が返る。
- 名前・型・初期値は Game Flow Editor で宣言できる（宣言すると書き間違いが問題になり、再生を始めると初期値が入る。`docs/design/game_flow.md`）。

## 再生したまま別のシーンへ

1. 再生中に切り替えると、出るシーンの `Finalize` が `PlayMode::HandOver` で戻り先を取り出し、`SceneFlow::HandOver` に預ける。
   ここで再生を始めたシーンなら、World の写し・時間・GameState・**元に戻すの履歴**（再生の印つき）を戻り先に詰める。移ってきたシーンなら、持っていた戻り先をそのまま渡す。
2. 入るシーンの `Initialize` が `TakeContinuingPlay` で受け取り、再生中から始める（`PlayMode::Continue`。このシーンの写しは持たない）。
3. 移った先で停止すると、`SceneFlow::ReturnToOrigin` で戻り先のシーンを**暗転なしで**作り直し、`TakeRestore` で受け取って、ファイルを読んだ上に写しを同じ番号で当て直す（再生する前の未保存の変更も、元に戻すの履歴も戻る）。
- 再生中に移った先で「読み直し」をすると、戻り先は捨てる（そのシーンでの新しい再生になる）。
- 持ち帰り（Keep）は、再生を始めたシーンでだけ効く（移った先の物は戻り先に居ない）。

## エディタ（Debug だけ）

画面の上のメニューバー（`IGame::DrawMainMenu` → `SceneManager` → いちばん上のシーン）。見出し（File / Scene）は英語、中身は日本語。

| メニュー | 中身 |
|---|---|
| File | New Scene...（Ctrl+N）・Open Scene...（Ctrl+O）・Save（Ctrl+S）・Save As...（Ctrl+Shift+S）・Reload（変更を捨てる） |
| Scene | New Scene...・検索・Recent（最近開いた5本）・All scenes（フォルダがそのままサブメニュー） |

- 今のシーンにチェック、起動シーンに `[start]`。右クリックで「起動シーンにする / 外す」（`game.json` を書き換える。ほかのキーはそのまま）。
- 一覧はメニューを開いた瞬間に読み直す。
- **編集中に保存していない変更があれば、別のシーンへ行く前に「Save / Don't Save / Cancel」を聞く**（Assets のダブルクリックも同じ）。保存に失敗したら進まない。
  変更の有無は「元に戻すの今いる手順が、保存したときの手順と違うか」（`EditorHistory::IsDirty`）。戻して保存した所に着けば変更なし。手順を捨てても（C# の入れ替え）変更ありは覚えている。ウィンドウの題はゲームの名前だけ（シーンの名前と `*` は出さない。2026-11-03 にユーザーの希望で外した）。
- **再生中に選ぶと、再生したまま移る**（C# の `Scene.Load` と同じ。暗転する）。再生中は New / Save / Save As を押せない。
- New Scene と Save As は名前を打つ（英数字と `_` `-`、フォルダは `/`。例 `stages/stage1`）。Save As の後はそのファイルを編集する（Unity と同じ）。

## C#

```csharp
// 扉に触れたら次のシーンへ（Sandbox の SceneDoor）
public override void OnHitEnter(Hit hit)
{
    GameState.SetString("cameFrom", Scene.Name);
    GameState.SetInt("doorsUsed", GameState.GetInt("doorsUsed") + 1);
    Scene.Load("room2");            // 暗転あり。Scene.Load("room2", fade: false) ですぐ
}
```
- `Scene.Name`・`Scene.Load(name)`・`Scene.Reload()`。境目は `NativeApi.LoadScene` / `GetSceneName` / `GetGameState` / `SetGameState` / `ClearGameState`。
- 見つからない名前は `false` を返し、問題として報告する（起動テストで数えられる）。
- `Scene.Exit("出口")`: ゲームの流れの線を通って移る（行き先と暗転は `resources/game_flow.json`。`docs/design/game_flow.md`）。

## 窓口

| 命令 | 中身 |
|---|---|
| `scene.list` | 全部のシーン（name・path・group・current・startup・duplicate）と最近開いたシーン |
| `scene.state` | 今のシーンの名前・パス・`dirty`・再生の状態・`fromOtherScene` |
| `scene.open {name}` か `{path}` | 開く。`unsaved: "discard"`（既定）/`"save"`、`fade`（既定 false）。再生中は再生したまま移る |
| `scene.new {name}` | 基本の形で作って開く（今のシーンの変更は捨てる） |
| `scene.save_as {name}` | 別名で保存して、以後そのファイルを編集する |
| `scene.startup {name?}` | 起動シーンを読む・書く（`""` で外す） |
| `gamestate.get {key?}` / `gamestate.set {key, value}` / `gamestate.clear` | シーンをまたぐ値 |
| `play.stop` | 移ってきたシーンなら、戻り先のシーンを開き直す（次の更新で） |

## Sandbox

- `main` の右奥に扉（`DoorToRoom2`）、`room2` の奥に扉（`DoorToMain`）。プレハブ `Door`（Collider の `hits` に `Player`、`SceneDoor` の `exit` に出口の名前。行き先は `resources/game_flow.json`）。
- `room2` の左上に `SceneInfo`（今のシーンの名前・どこから来たか・扉を通った回数。GameState から読む）。
- 台本 `scene_switch`: 扉で room2 へ（暗転の途中はまだ main・再生のまま・GameState が残る・表示）／再生中に main を開いても再生が続く／停止で再生を始めた main と、再生前の Box の位置・空の GameState へ／変更すると dirty・戻すと消える／無い名前は失敗。

## まだ無いもの

- シーンを足して読む（Unity の Additive・Unreal の Level Streaming）。UI は同じシーンの中で描けているので、要るようになってから。
- 読み込みを裏で進める（今は覆っている間に同期で読む）。重いシーンが出てきたら。
- GameState をファイルに保存する（セーブデータ）。
- 遷移の演出の種類（今は暗転だけ）と、シーンごとに演出を選ぶこと。
