# 4. シーンとエンティティ

（2026-11-07 時点）

## シーンの JSON
エディタで保存すると `resources/scenes/<名前>.json` になる。手で書いてもよい（同じ形）。
```json
{
  "systems": [ "PlayerInput", "InputCommand", "CommandMove", "Behaviours", "Transform", "Collision", "Camera", "Render", "Effects", "UI", "ColliderGizmo" ],
  "entities": [
    {
      "name": "Coin",
      "components": {
        "Transform": { "position": [ 0.0, 0.6, 3.0 ], "rotation": [ 45.0, 45.0, 0.0 ], "scale": [ 0.4, 0.4, 0.4 ] },
        "MeshRenderer": { "model": "engine:cube", "color": [ 1.0, 0.85, 0.2, 1.0 ] },
        "Spinner": { "degreesPerSecond": 90.0 }
      }
    }
  ]
}
```
- `components` のキーが部品の名前。エンジンの部品（`Transform` など）も C# の部品（`Spinner`）も同じ書き方。
- 部品の中のキーと意味は [付録 部品の一覧](15_components.md)。エディタでは欄にマウスを乗せると JSON のキーが出る。
- 親子は `Transform` の `"parent": "親の名前"`。位置は親から見た値になる。
- 知らない部品の名前を書いても消えない（動かないが、保存で書き戻す）。

## システムの順番（`"systems"`）
1回の更新は、ここに書いた順にシステムを回す。**部品を動かすには、それを処理するシステムが要る。**
- エディタの **+ 部品を足す** で付ければ、要るシステムが正しい位置に自動で入る（元に戻すと外れる）。今の一覧は Hierarchy の **システム（更新の順）** で見られる。
- JSON を手で書いて足りなければ、開いたときに `[Problem]` で知らせる（`Bot has PlayerInput, but "systems" has no "PlayerInput"`）。下の表の順に書き足す。

| システム | 役目 | 置く所 |
|---|---|---|
| `PlayerInput` → `InputCommand` | キー・パッドを読み、操作の名前にする | 最初 |
| `CommandMove` | 操作で動かす | 入力の後 |
| `Behaviours` | C# の Behaviour の Update | 動かす物は Transform より前 |
| `CharacterBody` | 歩く物を動かす（[キャラを歩かせる](19_character.md)） | Behaviours の後・Transform の前 |
| `Transform` | 位置・回転から行列を作る（親が先） | |
| `Collision` | 当たり判定・押し離し | Transform の後・Camera の前 |
| `Camera` → `Render` | カメラと 3D の描画 | |
| `Effects` | エフェクト | Render の後・UI の前 |
| `UI` | 画面の 2D | Render の後 |
| `ColliderGizmo` | 当たり判定の形を線で見る（Hierarchy の「当たり判定」） | どこでも |
C# の `ScriptSystem` も、クラスの名前でここに書ける。

## シーンを切り替える（C#）
```csharp
Scene.Load("stage2");        // 暗転して切り替える（予約。この更新は最後まで回る）
Scene.Load("stage2", false); // 暗転しない
Scene.Reload();              // 今のシーンをやり直す
string now = Scene.Name;     // 今のシーンの名前
```
- 名前はファイル名（フォルダは含めない）。同じ名前のファイルが2つあると開けない。
- 切り替えると、前のシーンの物（エンティティ・C# のフィールド）は全部消える。

## シーンをまたぐ値（`GameState`）
点数・進み具合・選んだキャラなどは `GameState` に置く。シーンを替えても、C# を入れ替えても残る。
```csharp
GameState.SetInt("coins", GameState.GetInt("coins") + 1);
string from = GameState.GetString("cameFrom");
if (GameState.Has("cleared")) { ... }
GameState.Remove("cleared");
```
- 消えるのは、ゲームを最初からやり直したときと `GameState.Clear()` だけ。
- エディタでは、停止すると再生を始めたときの値へ戻る。
- **static のフィールドに置かない**（スクリプトの入れ替えで消える）。

## シーンのルールを書く場所
「制限時間・勝ち負け」のようなシーン全体のルールは、**空のエンティティに C# の Behaviour を付けて**書く（専用の仕組みは無い）。例: `GameRule` エンティティに `StageTimer` を付ける。

## 例（Sandbox）
- 扉: プレハブ `Door` と `scripts/SceneDoor.cs`。プレイヤーが触れると `GameState` に来た所を書いて `Scene.Load`。
- `room2` の `SceneInfo` が、`GameState` の値を画面に出す。

## くわしく
`docs/design/scenes.md`
