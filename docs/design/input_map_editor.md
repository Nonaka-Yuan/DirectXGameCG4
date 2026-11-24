# 入力の割り当てを直す（InputMapLibrary・Input Map Editor）

（2026-11-20）

## なぜ要るか
キーとパッドの割り当て（`resources/input/*.json`）は JSON を手で書くしかなかった。名前（`Key.LeftShift`）を覚えていないと書けず、
書いても動いているゲームには効かない（`InputCommand` が1つずつ読んで持っていた）。
作る人がエディタでゲームの既定の割り当てを直せるようにする。**遊ぶ人がゲームの中で変える機能は作らない**（2026-11-20 にユーザーと決めた）。

## 形
| 物 | 中身 | ImGui |
|---|---|---|
| `InputMap`（`ECS/Input/InputMap`） | 読む（`Load`・`Parse`）・書く（`ToJson`）・名前と読む物の行き来（`FindControl`・`ControlName`・`ControlNames`）・押し始めた物を探す（`FindTriggeredControl`。②） | 使わない |
| `InputMapLibrary`（`ECS/Input/InputMapLibrary`） | パスごとに表を1つにして配る・`Save` で差し替える・書き換えを見て読み直す・窓口の `inputmap.*` | 使わない |
| `InputMapEditor`（`ECS/Input/InputMapEditor`。②） | 窓。DataDrivenGame が持つ（Debug だけ）。メニューの Game → Input Map Editor | 使う |

## 決まり
- **配る表は書き換えない。** 直すときは写しを取り、`InputMapLibrary::Save` で書いて差し替える。`InputCommand` は毎回の更新で `Get` から受け取り、表が替わったら**状態を名前で引き継ぐ**（押しっぱなしが「押した瞬間」にならない）。
- **手で書き換えたら約0.5秒で効く**（`DataDrivenGame::Update` が `Poll` を呼ぶ。止めている間も）。読み直して壊れていたら前の表のまま（問題は出す）。
- **操作の並びはファイルのまま**（`ordered_json` で読む）。保存の形はシーンと同じ `SceneSerializer::ToText`（上下左右の4つはキーごとに1行になる）。
- **ファイルを読むときは知らない名前を飛ばして問題に、窓口の命令では断る**（書いてから飛ばすと気づけないため）。知らないキー・`type` の打ち間違いも問題にする。
- 窓口とエディタが書けるのは `resources/input/<名前>.json` だけ（`IsEditablePath`）。
- **エディタは変えたらすぐ保存し、元に戻すは無い**（Game Flow Editor と同じ。git で戻す）。
- **押して決めるのを待っている間と、決めた物を離すまでは、ゲームに入力を渡さない**（`EditorView::IsCapturingInput`。Space を決めたら跳んだ、にならないように）。待つのは5秒、パッドは 0 番。
- 操作の名前を変えても、C# の `Input("Jump")`・シーンの `CommandMove.action` などは書き換えない。窓の「使っている所を探す」で確かめる。

## 使い方
- エディタ: メニューの Game → Input Map Editor（コマンドパレットの「Input Map Editor を出す」）。手引き 6 章。
- 窓口: `inputmap.list`・`inputmap.get {file}`・`inputmap.set {file, action, value}`（`value: null` で消す）。エディタは `inputmap.editor`・`inputmap.editor.state`・`inputmap.capture`（②）。

## 気をつけること
- 表は `InputMap::EditActions` で直せるが、**Library が配っている表に使わない**（動いている InputCommand の状態と並びがずれる）。
- 別のゲームを開くときは `InputMapLibrary::Clear`（パスはゲームのフォルダから）。
- `Mouse.*` は押して決めるでは拾わない（`ReadControlTriggered` が false。札や「やめる」を押すのもクリックなので、拾うと必ずマウスに決まる）。「+」のボタンか札の右クリックの一覧から選ぶ。2軸の側（スティックの一覧）に出すかは `IsAxisControl`。
