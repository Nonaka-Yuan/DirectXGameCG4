# UI エディタ（設計・2026-11-09。①・② と ③（2026-11-10）を作った）

画面の 2D（`docs/design/ui.md`）を、**見ながら手で組める**ようにする計画。
TomoEngine の UI（`ui_system.md`・`ui_editor_v3_plan.md`・`ui_editor_direct_manipulation.md`）と見比べて、ユーザーと決めた。

## なぜ要るか
- 今は UIRect の数を Inspector に打って、Game パネルで見て、また打ち直すしかない。どこに何があるかが画面で分からない。
- 置き方が「画面の1点＋位置＋大きさ」だけなので、**画面の下端いっぱいの帯・全画面のパネル・パネルの中に並べたボタン**が作れない。
- HP の**ゲージ**、伸ばしても角が崩れない**枠**（9スライス）、**ボタン**が無い。敵を作ると最初に要る物。

## 決めたこと（2026-11-09）
| 決めたこと | 中身 | なぜ |
|---|---|---|
| データはエンティティのまま | UI は今までどおり、UIRect・Image・Label などの部品を付けたエンティティとして**シーンの JSON** に入る | Hierarchy・Inspector・元に戻す・プレハブ・C# の `GetComponent`・窓口の命令が、そのまま UI にも使える。TomoEngine は UI をシーンの外の `.ui.json` に持つので、木・Undo・プレハブを UI 用にもう一組持っている。それを作らずに済む |
| 複数のシーンで使う HUD | **UI のプレハブ**にする（今のプレハブの仕組み） | TomoEngine の「共有レイアウト（uiPath）」に当たる物。プレハブを直せば、置いた全部のシーンに乗る |
| 編集は専用の UI パネル | UI だけを描いた絵を出すパネル。拡大・移動・画面の縦横比の切り替え・背景を選べる。上でつかんで動かす・伸ばす | TomoEngine は初め Scene ビューに重ねて編集していたが、3D のギズモと左ドラッグを取り合う・拡大できない、という不満から専用のキャンバスの窓に移した。最初からそちらにする |
| Inspector と Hierarchy は今の物 | UI パネルで選んだ物は、Hierarchy・Inspector でも選ばれる（選んでいる物は1つ） | TomoEngine は UI エディタの窓の中に自前の木とインスペクタを持つが、EwanEngine は UI もエンティティなので、分けると同じ物を2か所で直すことになる |
| 置き方は Unity と同じ形 | `anchorMin` / `anchorMax`（伸びる）・`pivot`・`position`・`size`・**親子**（親の四角の中に置く） | 簡単な形のままだと必ず作り直しになる（TomoEngine の判断と同じ）。今の `anchor` は「anchorMin = anchorMax」として読むので、今のシーンはそのまま動く |
| 最初の範囲 | ① 置き方と足りない部品 → ② UI パネル。**動き（タイムライン）と状態ごとの見た目（Hover / Pressed）はその後** | 器が無いと、あとの機能を確かめるのが Game パネルとの往復になる（TomoEngine の P1 を最優先にした理由と同じ） |

## ① 置き方と部品（ランタイム）

### UIRect（Unity の RectTransform と同じ考え方）
```json
"UIRect": { "parent": "HUD", "anchorMin": [0, 1], "anchorMax": [1, 1], "pivot": [0.5, 1],
            "position": [0, -24], "size": [-48, 40], "order": 2, "visible": true }
```
| キー | 中身 |
|---|---|
| `parent` | 親の UI の名前（Transform の `parent` と同じく名前で指す）。無ければ画面が親 |
| `anchorMin` / `anchorMax` | 親の四角の中の割合（0〜1）。**同じなら点**（今までの `anchor`）、**違えばその間に伸びる** |
| `pivot` | 自分の四角のどこを基準の点にするか |
| `position` | 基準の点の、アンカーからのずれ（基準 1920x1080 の画素） |
| `size` | 伸びない向きは大きさそのもの。伸びる向きは「アンカーの幅からの差」（`-48` なら左右 24 ずつ内側） |
| `order` / `visible` | 今までどおり。`visible` が false なら子も出ない |

- 四角の求め方は Unity と同じ（TomoEngine の `ui_system.md` §3B の式）。根の親は「画面の高さを 1080 にした大きさ」の四角（横は縦横比で変わる。今の伸び縮みの決まりのまま）。
- **今のファイルの読み方**: `anchor` があれば `anchorMin = anchorMax = anchor`。保存は新しいキーで書く。
- 描く順は今の `order`（同じなら作った順）。親子では**子は親の上**に描く（親の order の中で子を並べる）。
- 親子の道具は Hierarchy の木・`Hierarchy::SetParent`・`Rename`・プレハブの名前の付け直しを、Transform の `parent` だけでなく **UIRect の `parent` も見る**ように広げる。親を変えても画面の上の四角はそのまま（3D と同じ決まり）。

### 足りない部品
| 部品 / キー | 中身 |
|---|---|
| `Image.fill` | ゲージの塗り。`{ "amount": 0.7, "method": "horizontal", "origin": "left" }`（`vertical`・`radial` も）。HP は C# から `amount` を書く |
| `Image.slice` | 9スライス。`{ "left": 12, "right": 12, "top": 12, "bottom": 12 }`（絵の画素）。伸ばしても角が崩れない枠・ボタン |
| `Button` | マウスで押せる。`{ "action": "start", "colors": { "normal": [...], "hover": [...], "pressed": [...], "disabled": [...] }, "interactable": true }`。色は同じエンティティの Image に掛ける |
| `Label` の四角 | 伸びる UIRect の中で、文字を `align`（左・真ん中・右）と縦の寄せで置く。今の「pivot の点に合わせる」は点のときのまま |

- **ボタンを押したら**: 押したエンティティと、その親を順に辿って、付いている C# に `OnUIAction(string action, Entity source)` を呼ぶ（押した物の近くのスクリプトが受け取る。名前で書くので、JSON だけでボタンの意味を変えられる）。同じ名前は窓口の `ui.click` でも起こせる（台本で確かめる）。
- **入力の決まりとの関係**: ボタンはマウスだけ（ゲームの操作ではなくメニューの操作）。パッドとキーでボタンを選ぶ（フォーカス）は ③ でやる。そのときは `InputCommand` の名前（`UISubmit` など）を読む形にし、「AI も人も InputCommand だけを出す」を崩さない。
- 塗りと 9 スライスは、今の Sprite の上で頂点を作って描く（新しいパイプラインは足さない）。

## ② UI パネル（器）
```
┌ UI ──────────────────────────────────────────────────────────────┐
│ [選ぶ] | 縦横比 [16:9 ▼] | 拡大 [100% ▼] [全体] | 背景 [単色 ▼][■] | ✓スナップ │
├──────────────────────────────────────────────────────────────────┤
│                                                                  │
│      UI だけを描いた絵（基準 1920x1080 の枠・はみ出しは暗く）      │
│      選んだ物の枠と 8 つのつまみ・アンカーの印・親の四角          │
│                                                                  │
└──────────────────────────────────────────────────────────────────┘
```
- **UI だけを別の描き先へ描く**（`UISystem` に「この大きさの描き先へ描く」を足す）。背景は単色（色は選べる）か、**ゲームの最後の絵**を下に敷く。パネルの大きさと拡大に合わせた実際の画素で描く（字がにじまない）。
- 拡大と移動: ホイールでカーソルを中心に拡大、中ボタンのドラッグで移動、「全体」で枠に合わせる。
- 縦横比: 16:9 / 16:10 / 4:3 / 21:9 / 9:16。縦は 1080 のまま横だけ変わる（実際の伸び縮みの決まりと同じ）。端に付けた物が付いてくるかを確かめる。
- 選ぶ: クリックで、いちばん手前（order が大きい）の UI を選ぶ。同じ点をもう一度で奥の物（Debug ビューと同じ）。選んだ物は Hierarchy・Inspector でも選ばれる。
- 動かす: 四角の中をドラッグで `position`、8 つのつまみで `size`（伸びる向きは差の値）。Shift で縦横比を保つ、Ctrl でグリッドに吸い付く。
- **スマートガイド**: 親・兄弟の端と真ん中に近づくと吸い付き、線を出す（TomoEngine / Figma と同じ）。
- **アンカーのプリセット**: Inspector の UIRect に 4×4 の格子（左上〜右下・伸びる）。「位置と pivot も合わせる」のチェック付き（Unity は Alt / Shift で分かりにくい、という TomoEngine の反省）。
- 作る: Hierarchy の「+ UI」で、パネル・絵・文字・ボタン・ゲージのひな形を、選んでいる UI の子として作る。
- 元に戻す: つかみ始めからはなすまでを1つの手順として `EditorHistory` に残す（Inspector と同じ）。
- 窓口: `ui.view {aspect?, zoom?, background?}`・`ui.pick {x, y}`（パネルの上の点で選ぶ）・`ui.rect {name}`（解いた四角を返す）・`ui.click {name}`。絵は `screenshot {editor: true}`。
- 再生中も開ける（再生中の UI を見る）。いじった値は停止で戻る（ほかの値と同じ）。

## ② で作った形（2026-11-09）
- **描き先**: `UIPreview`（`ECS/UI/UIPreview`）。パネルの大きさの画面の形式の絵に、背景と **`UISystem::DrawTo`**（ゲームの絵と同じ関数・同じ Sprite と Text）で描く。拡大と移動は `DrawTo` の origin と scale。字は拡大した大きさのフォントで描き直す。描くのは **EcsScene::Draw の最後**（ImGui で決めた描き方を、そのフレームの描画で使う）で、描いたら `BindOffscreen` でゲームの絵へ戻す（EffectPreview と同じ）。
  - Sprite は描き先の大きさを `Sprite::SetTargetSize` で受ける（0 なら画面）。ゲームの絵を敷くために `Sprite::DrawSrv`（SRV のハンドルで描く）を足した（`DrawWithHandle` は水の描き方用で、根の署名の4つ目を使うため使えない）。
  - 背景の「ゲームの絵」は前のフレームの最後の絵。縦横比が違えば真ん中を切り抜く。**その間はゲームの絵に UI を描かない**（`UISystem::hideOnScreen`。描くと背景に UI が二重に見える。TomoEngine も同じ対処）。
- **操作の中身**は `UIEdit`（`ECS/UI/UIEdit`。ImGui に依存しない）: `Pick`（描く順の後ろから。同じ点で奥へ）・`Drag`（つかみ始めの四角＋動いた量 → 新しい四角 → `UILayout::PlaceIn` でアンカーと pivot を変えずに position と size へ）・`ApplyAnchorPreset`・`Create`。パネル（`SceneEditorUI.cpp`）と窓口（`ui.pick` / `ui.drag` / `ui.anchor` / `ui.create`）が同じ関数を呼ぶので、Development の台本（CI）で操作の答えを確かめられる。
  - つかみ始めの四角から毎回計算し直す（動いた量を足していかない）ので、吸い付きで値がずれていかない。
  - 吸い付き: グリッド（チェックか Ctrl。間隔は帯の欄）が先、無ければ親と兄弟の端・真ん中（6 画素以内。Alt で切る）。吸い付いた線を桃色で出す。Shift で角の縦横比を保つ。
  - はなしたときに、つかむ前の写しと比べて `EditorHistory` に残す（Ctrl+Z で戻る）。クリックだけ（2 画素未満）なら残さない。
- **アンカーのプリセット**: UIRect の Inspector の 4×4 の格子（`UIRectComponent::Inspect`。欄も決まった順に並べ直した）。「位置と基準点も合わせる」を外すと四角はそのまま、入れるとその点にぴったり / 親いっぱい。
- **ひな形**: Hierarchy の「+ UI」（パネル・絵・文字・ボタン（子に文字）・ゲージ（子に塗り））。選んでいる物が UI ならその子。コマンドパレットの「UI: ボタンを作る」など（画面の真ん中に）。
- 初めて開くときは画面の真ん中に広めに出す（"Engine" パネルが開いていれば、その隣にタブで重ねる）。
- 台本 `ui_edit`（ひな形・動かす / 伸ばす / 縦横比・真ん中への吸い付き・グリッド・元に戻す・アンカーのプリセット・手前から選んで奥へ・縦横比の切り替え）。手触りはユーザーに頼む。

## ③ 状態ごとの見た目と動き（設計・2026-11-10。③a〜③d を作った）
TomoEngine の `ui_animation_editor.md`・`ui_editor_v3_plan.md`（B モーション・D State Variants）と見比べて、ユーザーと決めた。

### 決めたこと（2026-11-10）
| 決めたこと | 中身 | なぜ |
|---|---|---|
| 状態は「違う値だけ」書いて自動で補間 | 部品 `UIStates` に、状態（hover / pressed / selected / disabled と好きな名前）ごとに **Normal と違う値だけ**を書く。状態が変わると、その値へ決まった秒数でなめらかに移る | Figma の Variants・TomoEngine の State Variants と同じ。「少し膨らむ」だけのためにアニメを1本作らずに済む。Unity の Button の3択（色 / 絵 / アニメ）だと、色以外は全部アニメになる |
| 動きはファイルにして名前で呼ぶ | `resources/ui/motions/<名前>.uimotion.json`。エフェクト・アニメ・音と同じく名前で流す | 「ポンと出る」「横から滑り込む」を色々な UI に使い回すため。TomoEngine は `.ui.json` の中に持つが、こちらは UI がシーンのエンティティなので、中に持つとシーンごと・UI ごとに写すことになる |
| 流すのは C# と、決まった時の自動 | C# から `PlayUIMotion("pop_in")`。加えて部品 `UIMotion` に「出たとき・消えるとき・状態が変わったとき」に流す名前を書ける | ボタン1つの演出にスクリプトを要らなくする（TomoEngine の Reactions の小さい版）。条件の矢印でつなぐグラフ（Rive のステートマシン）は作らない。大きく、TomoEngine でも作りかけのまま |
| エディタは UI パネルの下のタイムライン＋録画 | 置き場所を見ながら作る。録画を入れると、パネルで動かした値・Inspector で変えた値が今の時刻のキーになる | 別の窓だと UI パネルと行き来になる（② で専用のキャンバスを先に作った理由と同じ） |

### 守る形（ここが設計の芯）
- **保存してある値（authored）は、状態と動きで書き換えない。** 状態と動きは「見た目の上書き」（UI システムが持つ、保存しない値）にだけ書き、四角を解くとき・描くときに重ねる。
  - なぜ: 書き換えると、膨らんだ途中で保存したら膨らんだ大きさがファイルに残る・エディタで動かした値と取り合う・元に戻すが壊れる。TomoEngine も「非破壊のプレビュー」を不変条件にしている。
  - C# の `GetComponent` や窓口の `entity.get` が読むのは authored の値。見た目の値は `ui.rect` に `shown: true` を付けたときだけ返す。
- **重ねる順は固定**: authored → 状態（補間中は前の状態と混ぜる）→ 動き（流し始めた順）→ 四角を解く → 描く。TomoEngine が「State と Clip の取り合い」を避けるために決めた順と同じ。
- **状態の値は「その値にする」、動きの値は「authored からのずれ」。** 動きのトラックの既定は、位置・大きさは足す、拡大・不透明度・色は掛ける。だから「0 から 1 に膨らむ」動きは、どの大きさのボタンにもそのまま使える（使い回すためのいちばん大事な決まり）。絶対の値にしたいトラックは `"mode": "set"`。
- **当たり（ボタンの上か）は「状態を除いた四角」で見る。** 動き（滑り込み）は当たりも動かすが、hover で膨らんだ分は当たりを広げない。広げると、押して縮んだとたんに外れて hover と行き来する。
- **動きは既定で本当の時間で進む**（ゲームの時間のスロー・ヒットストップ・一時停止に従わない）。一時停止のメニューを動かすため。音の既定と同じ考え。`"gameTime": true` でゲームの時間に従う。
- **動きのイベントは音だけ。C# へ知らせない。終わったかも C# から読めない。** アニメーション（`docs/design/animation.md`）と同じ決まり。ゲームの流れの根拠は JSON の秒・フレームに置く（「見た目が終わったら次へ」にすると、見た目を直したら挙動が変わる）。

### 動かせる値（チャンネル）
「部品.キー」で書く（JSON のキーと同じ名前）。知らない名前は読むときに問題として報告する（打ち間違いが黙って無視されないように）。
| 名前 | 型 | 補間 |
|---|---|---|
| `UIRect.position` / `UIRect.size` / `UIRect.pivot` | 2つの数 | する |
| **`UIRect.scale`**（新しく足す。既定 [1, 1]） | 2つの数 | する。基準点を中心に、子ごと拡大（Unity の localScale）。字は拡大した大きさで描き直す |
| **`UIRect.opacity`**（新しく足す。既定 1） | 数 | する。子にも掛かる（親をフェードすれば中身ごと消える。TomoEngine はこれが無くて困った） |
| `Image.color` / `Label.color` / `Label.shadowColor` | 色 | する |
| `Image.fill.amount` | 数 | する |
| `Label.fontSize` | 数 | しない（つなぐと字の大きさごとにフォントができる。大きくするなら `UIRect.scale`。③a を作るときに変えた） |
| `Image.texture` / `Label.text` / `UIRect.visible` | 文字・真偽 | しない（切り替わる時に替わる。Unity の Sprite Swap に当たる） |
- 回しは後回し（今の文字の描き方は回せない）。`UIRect.scale` と `opacity` は動きが無くても使える普通の値として足す。

### 状態（`UIStates` 部品）
```json
"UIStates": {
  "seconds": 0.08, "ease": "out",
  "hover":    { "UIRect.scale": [1.05, 1.05] },
  "pressed":  { "UIRect.scale": [0.95, 0.95], "Image.color": [0.8, 0.8, 0.8, 1] },
  "selected": { "Image.color": [1, 0.9, 0.5, 1] },
  "disabled": { "UIRect.opacity": 0.5 }
}
```
- 今の状態は、自分から親へ辿って最初に見つかった「C# の `SetUIState` で決めた状態」か「Button の状態」から受け取る（③a を作るときに、SetUIState も子へ届くように広げた）。だからボタンの中の文字に `UIStates` を付ければ、ボタンに乗ったときに文字の色も変わる（Figma の Variants が子ごと持つのと同じことを、子のほうに書く）。
- Button の無い UI は C# の `SetUIState("open")` で状態を変える（好きな名前を書ける）。
- 状態ごとに秒と緩急を変えたいときは、その状態の中に `"seconds"` / `"ease"` を書く（そこへ移るときに使う）。
- Button の4色は残す。ただし **`UIStates` が付いた物には Button の色を掛けない**（両方掛かると二重になる。TomoEngine と同じ）。「+ UI」のボタンのひな形は `UIStates` で作るように変える（乗ると少し膨らむ・押すと沈む）。
- `selected` はパッド・キーで選んでいる物（③d）。それまでは C# の `SetUIState` か窓口からだけ入る。

### 動き（`.uimotion.json`）
```json
{
  "lengthSeconds": 0.35,
  "loop": false,
  "gameTime": false,
  "tracks": [
    { "value": "UIRect.scale", "keys": [
        { "seconds": 0, "value": [0, 0], "ease": "outBack" },
        { "seconds": 0.25, "value": [1, 1] } ] },
    { "value": "UIRect.opacity", "keys": [ { "seconds": 0, "value": 0 }, { "seconds": 0.12, "value": 1 } ] },
    { "target": "Title", "value": "UIRect.position", "keys": [
        { "frames": 0, "value": [0, -40], "ease": "out" }, { "frames": 18, "value": [0, 0] } ] }
  ],
  "sounds": [ { "seconds": 0.05, "sound": "ui_pop" } ]
}
```
- `target` は流した物から見た子の名前（`"Panel/Title"` で孫）。省けば流した物そのもの。子の名前で書くので、同じ形の UI（プレハブ）なら使い回せる。見つからない子は問題として報告する。
- 時間は秒でもフレームでも書ける（キーの名前に単位を書く決まり。`docs/design/time.md`）。
- 緩急（`ease`）はそのキーから次のキーまでの曲がり方。名前はエフェクトの `linear` / `in` / `out` / `inOut` に、UI で要る `outBack`（行き過ぎて戻る）・`outElastic`・`outBounce`・`step`（次のキーまで止まる）を足す。キーごとの曲線の取っ手（ベジェ）は後回し（TomoEngine も「区間の緩急」と「取っ手」を両方持っている。先に区間の緩急だけで足りるかを見る）。
- 流し終えた動きは、最後のキーの値のまま残さず外れる（authored に戻る）。残したいとき（出たまま・消えたまま）は `"hold": true`。`hide` で流す動きは終わってから `visible` を false にするので、hold は要らない。
- 同じ値を動かす動きが2つ流れたら、後から流したほうが勝つ（足す・掛けるは重なる）。

### 流し方（`UIMotion` 部品と C#）
```json
"UIMotion": { "show": "pop_in", "hide": "fade_out", "states": { "hover": "wiggle" } }
```
| いつ | 何が起こるか |
|---|---|
| `show` | 出たとき（シーンの始めに見えている物も、最初のフレームに流す＝入場） |
| `hide` | C# の `HideUI()` で消すとき。流し終えてから `visible` を false にする |
| `states` | その状態に入ったとき（状態の補間と一緒に流れる） |

C#（`Entity` のメソッド。境目は `NativeApi.UICommand` 1つ。③b を作るときに足した）:
| メソッド | 中身 |
|---|---|
| `PlayUIMotion(name, restart = true)` | 名前の動きを流す（`UIMotion` 部品が無くても流せる。流れている物は UI システムが持つ） |
| `StopUIMotion(name)` | やめる（authored に戻る） |
| `ShowUI()` / `HideUI()` | `visible` を変え、`show` / `hide` の動きを流す。`SetComponentJson` で `visible` を直接変えたときは動きを流さず、すぐ替わる |
| `SetUIState(name)` | Button の無い UI の状態を変える（これだけは JSON で渡す） |
| `FocusUI()` / `ClearUIFocus()` | パッド・キーで選ぶ物を決める / やめる（③d） |

### エディタ
- **状態を見る・直す**: UI パネルの帯に「状態」の欄（Normal / hover / pressed / selected / disabled と、その物にある名前）。Normal 以外を選ぶと、パネルはその状態の見た目で描き、**パネルで動かした値・Inspector で変えた値はその状態の上書きに入る**（authored は変わらない）。編集中はパネルの縁に「hover を直しています」と色の帯を出す（どこに書いているかを取り違えないように）。
- **タイムライン**（UI パネルの下。たためる）: 動きのファイルを選ぶ / 新しく作る。選んでいる UI に流した形で見せる。行はトラック（対象・値）、キーは菱形。ルーラーをクリック・ドラッグで時刻を動かす（見た目の上書きにだけ書くので、保存してある値は変わらない）、▶ と繰り返し、キーをドラッグで時刻を動かす・Delete、右クリックで緩急、長さ。
- **録画（●）**: 入れている間、パネルと Inspector で変えた値が、今の時刻のキーになる（無いトラックは作る。値は authored からのずれに直して入れる）。
- 状態の編集と録画は**同じ仕組み**にする: 「変える前の写しと、変えた後を比べて、違った値を authored / 状態 / キーのどれに書くか」を切り替えるだけ。`EditorHistory` が今やっている比べ方を使う。
- 動きのファイルの元に戻すは、エフェクトエディタと同じくファイルの中身の写しで持つ。保存したときだけ、流れている動きを読み直す（エフェクトエディタと同じ）。
- 窓口: `ui.state {name, state}`（見せる状態を決める）・`ui.motion {name, motion, seconds?}`（その時刻の見た目にする）・`ui.rect {..., shown: true}`・`uimotion.*`（キーを打つ・動かす。パネルと同じ関数を呼ぶ。`UIEdit` と同じ考え）。

### ③a で作った形（2026-11-10）
- `ECS/UI/UIStates`: `UIShown`（見た目の値）・`UIChannel`（動かせる値の表。読む・書く・混ぜる）・`UIEase`（緩急）・`UIStatesComponent`・`UIStates::Update` / `StateOf` / `Target` / `ShownOf`・`UIStates::EditScope`。
- 移り方: 状態が変わったら「今の見た目」から移り始める（移っている途中で変わっても跳ばない）。行き着く値は毎刻み、保存してある値から作り直す（移っている途中に保存してある値を変えても付いてくる）。
- **エディタの「状態を直す」は `EditScope` 1つ**: 作ると、部品の動かせる値に「その状態の値」を入れる → いつもの編集（UI パネルのつかむ・Inspector の欄・窓口の `ui.drag`）がその値を変える → 壊すときに、変わった値を UIStates のその状態へ写し（保存してある値と同じなら上書きを消す）、部品を元の値に戻す。履歴の写しは入れ替える前に取り、履歴に残すのは戻した後（だから元に戻すは UIStates の変化として戻る）。③c の録画も同じ形で作る。
- 状態のプレビューは `UIStates::preview`（選んだ物と子をその状態で見せる。UI パネルの「状態」の欄が毎フレーム決める。窓口 `ui.state {preview: true}` も欄を書き換える）。
- 窓口: `ui.hover` / `ui.press`（マウスの代わりの指 `UISystem::remotePointer`。OS の入力を通さない）・`ui.state`・`ui.rect {shown: true}`。
- 台本の `at` に `\.`（キーの中の点。`UIStates.hover.UIRect\.scale`）と `"missing": true`（そこに値が無い）を足した。
- 気をつけること: UI パネルでつかんで動かす計算（`UIEdit::Drag` と `PlaceIn`）は、親に `scale` が 1 でない物があると、ずれる（拡大の内側の座標に戻していない）。保存してある `scale` は 1 のまま使い、膨らませるのは状態で、という使い方なら起きない。
- 台本 `ui_states`。ui_demo のボタンに UIStates を付けた。手触り（膨らむ量・秒）はユーザーに頼む。

### ③b で作った形（2026-11-10・`ECS/UI/UIMotion`）
- `UIMotionAsset`（読んだ動き。トラック = 対象・チャンネル・重ね方・キー）・`UIMotionLibrary`（名前で引く。半秒ごとに書き換えを見て読み直し、流れている物も新しい中身へ）・`UIMotionComponent`（show / hide / states）・`UIMotions`（`Play` / `Stop` / `Show` / `Hide` / `Update` / `Compose`）。
- **流れている動きは UIRect の `runtime.motions` が持つ**（`UIMotion` 部品が無くても流せるように。保存しない）。トラックの対象は流し始めたときに子の名前で探して覚える（プレハブの `Title#2` も `Title` で）。
- **見た目の値は UIRect の `runtime.shown` に1つ**（`UIMotions::Compose`。保存してある値 → UIStates の値 → 動きを流し始めた順に重ねる）。`UIStates::ShownOf` はこれを読む。③a では UIStates の runtime に持っていたのを移した（動きだけの物にも見た目の値が要るため）。
- UISystem の Update の順: 保存してある値で解く → ボタン → `UIStates::Update` → `UIMotions::Update`（決まった時に流す・進める・音・終わり）→ `UIMotions::Compose` → 分身。
- 時間は `kFixedDeltaTime` を1刻みずつ（本当の時間。`gameTime` なら `world.Clock().DeltaTime()`）。
- show は「見えている（自分と親が全部 visible）に変わったとき」。再生を始めた最初の刻みは「見えていなかった」とみなすので、入場が流れる。止めている間は流さない（編集で出し入れするたびに流れないように）。
- C# の境目 `NativeApi.UICommand(world, id, command, name, flag)`（0 流す・1 やめる・2 ShowUI・3 HideUI・4 FocusUI・5 選ぶのをやめる）。SetComponentJson では「部品が無くても流す」ができないため、1つ足した。
- 窓口: `ui.play`（`stop` でやめる）・`ui.show`・`ui.hide`・`ui.motion`（その時刻で止めて見せる）・`ui.rect` の `motions`（流れている名前）。台本 `ui_motion`。

### ③c で作った形（2026-11-10・`ECS/UI/UIMotionEditor`・`SceneEditorUI.cpp` の `DrawUITimeline`）
- `UIMotionEditor`（ImGui に依存しない）が、開いた動きの写し・対象（root）・時刻・録画・元に戻す（ファイルの中身の写し。ドラッグの間は 0.4 秒ごとにまとめる）を持つ。パネルと窓口の `uimotion.*` が同じ関数を呼ぶ。
- 見せ方は `UIMotions::preview`（対象に、今の時刻で止めて重ねる。いちばん上）。タイムラインを閉じると見せるのをやめる。
- **録画は `RecordScope`。③a の `EditScope` と同じ形**（共通の基底 `UIEditRedirect`）: 作ると部品に「保存してある値 ＋ 開いている動きの今の時刻の値」を入れ、いつもの編集を通し、End で変わった値をトラックの重ね方で「保存してある値からのずれ」に直してキーにする。`SceneEditor::BeginUIEdit` が「録画 → 状態 → そのまま」の順に選ぶので、UI パネル・Inspector・窓口の `ui.drag` の3つの入口が同じ扱いになる。
- 値を比べるときは `UIChannel::Same`（数は 1/1000 まで同じ）。動かす計算の丸め（6e-05 など）で、触っていない値のトラックを作らないため。
- 保存はシーンと同じ書き方（`SceneSerializer::RoundFloats` と `ToText`。数だけの配列は1行）。保存したら `UIMotionLibrary::Forget`。
- **カーブの表示**（2026-11-10。ユーザーの頼み「タイムラインはカーブエディターみたいなのを使いたい」）: 1 段目の「キー / カーブ」で切り替える（`UIView::curve`）。選んだトラックの値を、`UIMotionAsset::Evaluate`（緩急を入れた本当の値）を 2 画素ごとに取って線にする。エフェクトエディタのカーブ（点を直線でつなぐ）と違い、キーの間の緩急の形がそのまま見える。成分（X/Y・R/G/B/A）を選んで動かし、ほかの成分は薄く描く。縦の範囲はカーブの最小〜最大で、つかんでいる間は始めたときのまま。点をつかむと `UIMotionEditor::DragKey`（時刻と値を一緒に。元に戻すは1つにまとめる）、ダブルクリックで `AddKey`（その時刻の今の値で足すので形が変わらない）。いちばん下に、選んだキーの時刻・値・緩急の欄（数でない値もここで直す）。取っ手（ベジェ）はまだ無い（区間の緩急だけ）。
- 再生の操作（2026-11-10。ユーザーが試して頼んだ）: ▶ / ‖ は同じボタン（ImGui の ID を `##` で固定。絵が替わっても同じ物）、■ は止めて 0 秒へ（`UIMotionEditor::Stop`。Game ビューの停止と同じく始めの見た目へ）。ルーラーは押している間ずっと時刻を合わせる（`IsItemActive`。前は押し始めに立てる印で見ていて、一度流すと動かなくなると言われた）。
- 台本 `ui_timeline`（新しい動きを開く・録画で2つのキー・保存してある値は変わらない・止めた時刻の見た目・キーの時刻と緩急・元に戻す・カーブで値を変える / 形を変えずに点を足す・閉じると見せない）。保存は台本ではしない（ファイルが残るため。手で確かめた）。

### ③d で作った形（2026-11-10・`UISystem` の `focus` / `UpdateFocus` / `NextFocus`）
- 選んでいる物は `UISystem::focus`（1つ）。Button の状態に `Selected` を足した（押している > 選んでいる > 乗っている。Unity と同じ順）。`Button.selectedColor` / `selectFirst` を足した。
- **キーとパッドは UISystem が直接読む**（矢印・Enter、XInput の十字キー・A）。マウスと同じく UI の入力で、ゲームの操作（InputCommand）とは分ける。動かす左スティックは読まない。何も選んでいないときは `selectFirst` の物だけを選ぶ（決めていないゲームで、十字キーで急に選ばれて A で押してしまうのを防ぐ）。
- 隣の探し方: 向きの先にある選べるボタン（見えていて押せる）のうち、「向きに沿った距離 ＋ 横のずれ × 2」がいちばん小さい物。
- 台本（`-test`）の間は OS のマウス・キー・パッドを読まない（台本の窓の上にユーザーのマウスがあると hover になって結果が変わった）。窓口の `ui.hover` / `ui.press` / `ui.nav` / `ui.focus` で動かす。
- 台本 `ui_focus`。

### 段階
| 段階 | 中身 | 確かめ方 |
|---|---|---|
| ③a（済・2026-11-10） | 見た目の上書きの層・`UIRect.scale` / `opacity`・`UIStates`（親のボタンから受け取る・補間）・C# の `SetUIState`・Inspector で状態の値を足す / 消す・UI パネルの「状態」の欄 | 台本: `ui.hover` / `ui.press`（③a で足す。今あるのは押して離す `ui.click` だけ）のあと決まった秒で `shown` の四角が膨らむ・authored は変わらない・当たりは膨らまない。絵を撮る。手触りはユーザー |
| ③b（済・2026-11-10） | `.uimotion.json`・`UIMotion`（show / hide / states）・C# の `PlayUIMotion` / `ShowUI` / `HideUI`・音・本当の時間 | 台本: 流して決まった秒の `shown` の値・hide の後に visible が false・一時停止中も進む |
| ③c（済・2026-11-10） | タイムライン・キーの操作・録画・状態の編集を同じ仕組みに | 窓口の `uimotion.*` で台本。手触りはユーザー |
| ③d（済・2026-11-10） | パッド・キーでボタンを選ぶ（フォーカス・selected・決定で押す） | 台本: `ui.nav` で選ぶ物が移る・決定で `OnUIAction`（`input.press` は InputCommand を通る入力なので使わない。下の ③d） |

各段階で手引き（`docs/guide/09_ui.md`）と `docs/design/ui.md` を直す。

## その後（③ でも作らない）
- 値をつなぐ: Label の `"text": "HP {hp}"` の `{hp}` を `GameState` から埋める（TomoEngine の uibind。C# を書かずに数を出す）。
- C# から型で触る（`entity.UI.Text = ...`。今は JSON の文字を組み立てている）。
- 3D の物の上に出す UI（頭の上の HP・名前）。
- 複数を選ぶ・そろえる・等間隔に並べる。
- 動きの曲線の取っ手（ベジェ）・時差（スタガー）・文字ごとの動き・回し・パスに沿って動く。

## 段階と確かめ方（① と ②）
| 段階 | 中身 | 確かめ方 |
|---|---|---|
| ①a（済・2026-11-09） | UIRect の伸びる置き方と親子（Hierarchy・プレハブの親子も） | 台本: 画面の縦横比を変えても、端の帯は端いっぱい・パネルの中の子は親に付いてくる。今のシーンの見た目が変わらない（起動テストの絵） |
| ①b（済・2026-11-09。円の塗りは後回し） | `Image.fill`・`Image.slice`・`Button`・Label の四角 | 台本: `ui.click` で `OnUIAction` が届く・塗りの割合で四角の幅が変わる。絵を撮って見る |
| ②a（済・2026-11-09） | UI パネル（描き先・拡大・縦横比・背景・クリックで選ぶ） | 窓口で縦横比と拡大を変えて `screenshot {editor:true}` |
| ②b（済・2026-11-09） | つかむ・伸ばす・スナップ・ガイド・アンカーのプリセット・「+ UI」 | 手触りはユーザーに頼む。値は台本（窓口から同じ操作を呼ぶ） |

各段階で手引き（`docs/guide/09_ui.md`）と `docs/design/ui.md` を直す。

## TomoEngine と変えた所
| TomoEngine | EwanEngine | なぜ |
|---|---|---|
| UI はシーンの外の `.ui.json`。`UINode` の木を UICanvas が持つ | シーンのエンティティ | ECS の道具（木・Undo・プレハブ・C#・窓口）をそのまま使える |
| 共有レイアウト（`uiPath`） | UI のプレハブ | 同上 |
| UI エディタの窓の中に、自前の木・インスペクタ・タイムライン | パネルは絵と直接の操作だけ。木と値は今の Hierarchy・Inspector | 同じ物を2か所で直さない |
| ボタンは actionId → EventBus → ゲームが名前で受ける | action の名前 → 押した物から親へ辿って C# の `OnUIAction` | EventBus は無い。近くのスクリプトが受けるほうが、どこで受けているかを追いやすい |
| 置き方（RectTransform）・ゲージ・9 スライス・専用のキャンバス・スマートガイド・アンカーのプリセット | 同じ | 使ってみて良かったと TomoEngine の文書にある物 |
| 動き（クリップ）は `.ui.json` の中 | `.uimotion.json` のファイルを名前で呼ぶ。トラックは authored からのずれ | 色々な UI に使い回すため（③） |
| Reactions（トリガ 12 種 → クリップ＋アクション）とステートマシン | `UIMotion` の show / hide / states だけ。グラフは作らない | 小さく始める。ボタンが押されたときの処理は今の `OnUIAction` |
| 動きのイベントで C# のコールバック | 音だけ | アニメーションと同じ決まり（見た目を直すと挙動が変わるのを防ぐ） |
| 状態・動き・録画で別々の書き込み | 「変える前と後を比べて、書く先を切り替える」1つの仕組み | 状態の編集と録画の作りを1つで済ませる |
