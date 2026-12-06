# 画面の 2D（UIRect・Image・Label と UI システム）

HUD（点数・体力・操作の案内）やメニューを、シーンの JSON に書けるようにするもの。
エンジンには前から Sprite・Text・Font の型があったが、ECS からは使えなかった（旧 API のゲームが直接使っていた）。

## 部品（場所と中身を分ける）
3D の「Transform（場所）と MeshRenderer（中身）」と同じ分け方（Unity の RectTransform と Image / Text）。
```json
{ "name": "ScoreLabel", "components": {
    "UIRect": { "anchor": [1, 0], "position": [-70, 58], "pivot": [1, 0], "order": 1 },
    "Label":  { "text": "SCORE 0", "fontSize": 56, "weight": 700, "color": [1, 0.9, 0.35, 1] } } }
```
| 部品 | 値 |
|---|---|
| `UIRect` | `parent`・`anchorMin` / `anchorMax`・`pivot`・`position`・`size`・`scale`・`opacity`・`order`・`visible`（Unity の RectTransform と同じ。下の「置き方と親子」。2026-11-09 に 1点の `anchor` から広げた。`scale` と `opacity` は 2026-11-10） |
| `UIStates` | 状態ごとの見た目（hover / pressed などで Normal と違う値だけ）。下の「状態ごとの見た目」 |
| `UIMotion` | 決まった時（出たとき・消すとき・状態に入ったとき）に動き（`.uimotion.json`）を流す。`docs/design/ui_editor.md` の ③b |
| `Image` | `texture`（"engine:white1x1.png" かゲームの resources からのパス）・`color`。白に色を掛ければ色の四角。`fill`（ゲージの塗り）・`slice`（9 スライス） |
| `Button` | `action`・`interactable`・`normalColor` / `hoverColor` / `pressedColor` / `disabledColor`（Image の色に掛ける） |
| `Label` | `text`（UTF-8・日本語可・"\n" で改行）・`font`（既定 "engine:NotoSansJP"）・`fontSize`・`weight`（400/500/700）・`color`・`align`（left/center/right。複数行の寄せ方）・`shadow` と `shadowColor`（a が 0 なら影なし） |

- 同じエンティティに Image と Label があれば、絵の上に文字。
- Label の置き方: UIRect の pivot の点に、**文字列全体のその点**を合わせる（pivot (1,0) なら右上揃え）。`size` は使わない（文字の大きさで決まる）。
- シーンの `"systems"` に `"UI"` を **Render の後に**並べる（3D の上に描く。Sprite のパイプラインは深さを見ない）。

## 置き方と親子（2026-11-09・`ECS/UI/UILayout`）
- 四角を解くのは `UILayout::Resolve`（ECS の World を読むだけ。描画にも GPU にも依存しない）。**Unity と同じ式**: 親の四角の中でアンカーの2つの角を出し、大きさ = アンカーの幅 + `size`、基準の点 = 2つの角を `pivot` の割合で分けた点 + `position`。点のアンカー（anchorMin = anchorMax）なら、前の「anchor の点 + position」と同じ。
- 根の親は画面（縦は 1080、横は画面の縦横比で決まる幅）。並びは**描く順**: 親の次にその子、兄弟は `order` の小さい順（同じなら World に入った順）。親の `visible` が false なら子も出ない。
- 親の名前が見つからない・UI でない・輪になっている物は、画面を親として解き、1回だけ問題として報告する。
- **親子の道具は Transform と UIRect の両方を見る**（`Hierarchy::ParentName`: UIRect を持つ物は UIRect の `parent`、それ以外は Transform の `parent`）。木・`SetParent`（UI は画面の上の四角を保つよう `position` と `size` を計算し直す。`UILayout::PlaceIn`）・`Rename`・プレハブ（出すときの名前の付け直し・消すとき子も・書き出すときの根の parent）・C# の `Parent` / `FindChild`。UI の親は UI だけ、3D の親は 3D だけ。
- 前の `anchor` は anchorMin = anchorMax として読む。保存は新しいキー（`parent` は空なら書かない）。
- 窓口 `ui.rect {name, aspect?}` が解いた四角を返す（`aspect` で、ほかの縦横比の画面の答えも出せる。UI パネルの縦横比の切り替えも同じ関数を使う予定）。台本 `ui_layout`。

## ゲージの塗り・9 スライス・ボタン（2026-11-09）
- **塗り**（`Image.fill`）: `UILayout::ApplyFill` が「縮めた四角」と「絵のどこを使うか（UV）」を出す（窓口の `ui.rect` の `fill` も同じ関数）。横は left / right、縦は top / bottom から。絵は潰さずに切る。円の塗りは無い（四角形 1 枚では描けないので、要るときに頂点を作る）。知らない向きは 1 回だけ問題として報告する。
- **9 スライス**（`Image.slice`）: 絵の端の画素（`TextureManager::GetTextureSize` で割合に直す）を同じ太さで角に置き、辺と真ん中を伸ばす。四角が端より小さければ端を同じ割合で縮める。**1 つの Sprite を 9 回描く**（Sprite は描くたびに頂点と定数をリングへ写すので、同じ物を場所を変えて何度描いてもよい）。塗りと一緒なら、縮んだ四角を 9 スライスで描く。新しいパイプラインは足していない。
- **ボタン**: `UISystem::UpdateButtons` が、カーソルの下の**いちばん手前の物**（描く順の後ろから。絵かボタンのある物）を探す。それがボタンなら hover、押し始めたボタンの上で離したら押したことにする（外へ出て離したら取り消し）。色は状態の色を Image に掛ける（Unity の Color Tint と同じ既定値）。
  - **押せるのは再生中の Game ビューだけ**（止めている間と Debug ビューのマウスはエディタの物）。カーソルの位置は `GetGameViewCursor`（Application。ゲームの絵の中の 0〜1。Debug ではパネルの上なら読まない）。
  - **押したことは C# が取りに来る**（当たり判定と同じ形）: `UIEvents::Click` が、押したボタンと親・祖先の全部に控えを入れる → 次の更新の Behaviours が `NativeApi.GetUIActions` で読み、`OnUIAction(action, source)` を呼ぶ → UISystem の Update の頭で控えを空にする。1 フレーム遅れるが、毎回同じ順で決まる。親まで届けるのは、メニューの親に 1 本書けば中のボタンを全部受けられるようにするため（どこで受けているかも木を辿れば分かる）。
  - パッドとキーでボタンを選ぶのは `UISystem::focus`（`docs/design/ui_editor.md` の ③d）。
  - UIStates の付いたボタンには色を掛けない（状態の見た目は UIStates。2026-11-10）。
- **四角の中の文字**: UIRect が伸びている向きだけ、`align` / `verticalAlign` で四角の中に寄せる。伸びていない向きは前のまま（pivot の点に合わせる）なので、今のシーンの文字は動かない。
- 台本 `ui_parts`（押すと親の C# に届く・1 回だけ・押せない / 隠れたボタンは押せない・塗りの四角）。見本のシーンは Sandbox の `ui_demo`（`scripts/UIDemo.cs`。台本 `ui_demo`）。

## 拡大・不透明度と状態ごとの見た目（2026-11-10・`ECS/UI/UIStates`）
- **`scale`**: `UILayout::Resolve` が、子を「親の拡大を当てる前の四角（`Node::layout`）」の中で解き、親から子へ掛け合わせた拡大（基準点が中心）で画面へ移す（Unity の localScale と同じ）。`Node::scale` は掛け合わせた拡大で、字の大きさ（フォントを作り直す）・影・9 スライスの端に掛ける。
- **`opacity`**: 親から子へ掛け合わせ（`Node::opacity`）、Image と Label の色の a に掛ける。0 なら描かない。
- `scale` / `opacity` は既定のままなら保存しない（今のシーンのファイルを変えない）。
- **状態ごとの見た目**（`UIStates` 部品）の決まりは `docs/design/ui_editor.md` の ③。ここでは描き方だけ:
  - 保存してある値は書き換えない。状態と動きを重ねた値は UIRect の `runtime.shown`（`UIShown`。`UIMotions::Compose` が作る）に持つ。
  - `UILayout::Resolve(world, rootWidth, shown)`: shown が true なら見た目の値で解く。**描く（`DrawTo`）のは shown、当たり（`UpdateButtons`）・エディタの操作・窓口の `ui.rect` は保存してある値**（`ui.rect` は `shown: true` で見た目）。
  - UISystem の Update の順: 保存してある値で解く → ボタン → `UIStates::Update`（ボタンの状態を見る。刻みは `kFixedDeltaTime` で本当の時間）→ 分身（状態で替えた絵で作る）。
  - UIStates の付いた物には Button の色を掛けない。

## 座標と大きさ（基準 1920x1080）
- 値は全部、基準の 1920x1080 のピクセルで書く。描くときに**画面の高さに合わせて**伸縮する（倍率 = 画面の高さ / 1080）。
- 点の求め方: `pivot の点 = anchor × 画面の大きさ + position × 倍率`。四角はそこから `pivot × size × 倍率` だけ戻した所から。
- 横は `anchor` で寄せるので、横に広い画面では、端に付けた物は端に付いたまま、真ん中が広がる（Unity の Canvas Scaler の Match Height と同じ）。
- 字は**実際の画面での大きさでフォントを作り直す**（`fontSize × 倍率`）。拡大しないので、にじまない。

## 描く仕組み（`ECS/UI/UISystem.cpp`）
- **GPU の物（Sprite・Text・Font）は UISystem が持つ**（部品は値だけ）。RenderSystem と同じく、Update で分身を作る・捨てる（捨てるのは `DeferDelete`）、Draw で置いて描く。
- 絵が変わったら Sprite を作り直す（Sprite は作ったときに絵の大きさを覚えるため）。
- フォントは「名前 × 太さ × 実際の字の大きさ」ごとに1つ作って覚える。**字の大きさを毎フレーム変えると、そのたびにフォント（と字の置き場のテクスチャ）が増える**ので、大きさを動かす演出は UIRect の size か、別の仕組みで。
- 描く順は `order`、同じなら作った順（並べ替えは安定）。
- 知らないフォント・絵・`align` は、1回だけ問題として報告する（起動テストで落ちる）。

## C# から
- 文字を変える: `entity.SetText("SCORE 7")`（中身は `SetComponentJson("Label", ...)`）。**変わったときだけ**呼ぶ（毎フレーム JSON を作らない）。
- 位置・色など: `SetComponentJson("UIRect", "{\"position\":[...]}")`。
- ゲージ: `entity.SetFill(0.7f)`（Image の `fill.amount`。変わったときだけ）。
- ボタン: Behaviour の `OnUIAction(string action, Entity source)`。
- 動き: `entity.PlayUIMotion("bump")`・`StopUIMotion`・`ShowUI()`・`HideUI()`。パッド・キーで選ぶ: `FocusUI()`・`ClearUIFocus()`（境目は `NativeApi.UICommand`）。
- 状態: `entity.SetUIState("open")`（UIStates の状態。`""` で Button の状態に戻す。中身は `SetComponentJson("UIStates", {"state": ...})`。`state` は保存しない）。
- Sandbox の例: `ScoreBoard`（点数を持って Label に出す）、`Shot`（コインを取ったら ScoreBoard に点を足す）。Behaviour どうしは、相手の public な値を JSON で読み書きしてやり取りする。

## フォント
- エンジンの既定は `EwanEngine/resources/fonts/NotoSansJP-VF.ttf`（Noto Sans JP の可変フォント。Convoy のものを写した。Convoy の分はそのまま）。
- ライセンスは SIL Open Font License 1.1。本文は同じフォルダの `OFL.txt`。**配布するときはフォントと一緒に入れる**。
- `"engine:Name"` は `resources/fonts/` の `Name.ttf` / `Name-VF.ttf` / `Name.otf` を探す。それ以外はゲームのフォルダからのパス。

## 3D の点に置く（2026-12-06・`worldAnchor`）
敵の頭の上の体力のゲージ・当たった所のダメージの数のように、**3D の物に重ねる文字**のための最小の形。
- UIRect に `worldAnchor: true` と `worldPoint`（m）を書くと、**画面の代わりに「その点をカメラで写した所（大きさ 0 の四角）」を親にして**解く。`position` はそこからの画素のずれ、`pivot` は今までどおり（(0.5, 1) なら文字の下の真ん中を点に合わせる）。
- `worldFollow` に 3D の物の名前を書くと、`worldPoint` はその物の（ワールドの）位置からのずれになり、毎フレーム付いていく。**見つからなければ出さない**（消えた敵の文字が残って見えないように）。
- 写すカメラは **RenderSystem が直前に描いたカメラ**（`EditorView::GetLastView` / `GetLastProjection`。エフェクトと同じ）。UI は Render の後に描くので、その絵の上にずれずに重なる。揺れ・ブレンドもそのまま入る。
- カメラの後ろ（写した w が 0 以下）なら出さない。まだ一度も描いていないときも出さない。
- 効くのは**根の UI だけ**（親の UI がある物は親の四角の中に置く。子を付ければ、写した点にまとめて付いていく）。
- 写すのは `UILayout::Resolve` の根の親を決める所（`RootParent`）だけ。描く・当たり・窓口の `ui.rect`・エディタの操作は同じ関数を通るので、どれも同じ場所になる。
- **UI は 3D の物の子にできない**（UI の親は UI だけ）ので、付いていく相手を消しても UI は一緒に消えない。消すのは使う側（Sandbox では `FollowLabel` が相手が居なくなったら自分を消す）。
- 保存は `worldAnchor` が true のときだけ（今のシーンのファイルを変えない）。
- 台本 `shooter_damage_text`（付いていく・浮かぶ・跳ねた色・消える・カメラの後ろは出さない）。

## まだ無いもの
- 円の塗り（下）。値をつなぐなど（`docs/design/ui_editor.md` の「その後」）。
- 円の塗り（クールダウン）。
- 画面の大きさを変えたときの確認（今の確認は 1920x1080 の画面だけ）。
- 3D の点に置いた UI の大きさを、カメラからの距離で変える（今はいつも同じ大きさ）・物に隠れたら隠す。

## 確かめ方（2026-10-30）
- 起動テストの絵で、右上の点数のパネル（黒の半透明）と黄色の "SCORE 0"、下の真ん中の日本語の操作の案内（影つき）が出る。
- 窓口で箱をコインに向けて "Fire" を押すと、点数が 1 → 6（BigCoin は 5 点）→ 7 に変わる。
