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
| `UIRect` | `anchor`（画面のどこを起点に。(0,0) 左上〜(1,1) 右下）・`position`（起点からのずれ）・`size`・`pivot`（自分のどこをその点に合わせるか）・`order`（大きいほど手前）・`visible` |
| `Image` | `texture`（"engine:white1x1.png" かゲームの resources からのパス）・`color`。白に色を掛ければ色の四角 |
| `Label` | `text`（UTF-8・日本語可・"\n" で改行）・`font`（既定 "engine:NotoSansJP"）・`fontSize`・`weight`（400/500/700）・`color`・`align`（left/center/right。複数行の寄せ方）・`shadow` と `shadowColor`（a が 0 なら影なし） |

- 同じエンティティに Image と Label があれば、絵の上に文字。
- Label の置き方: UIRect の pivot の点に、**文字列全体のその点**を合わせる（pivot (1,0) なら右上揃え）。`size` は使わない（文字の大きさで決まる）。
- シーンの `"systems"` に `"UI"` を **Render の後に**並べる（3D の上に描く。Sprite のパイプラインは深さを見ない）。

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
- Sandbox の例: `ScoreBoard`（点数を持って Label に出す）、`Shot`（コインを取ったら ScoreBoard に点を足す）。Behaviour どうしは、相手の public な値を JSON で読み書きしてやり取りする。

## フォント
- エンジンの既定は `EwanEngine/resources/fonts/NotoSansJP-VF.ttf`（Noto Sans JP の可変フォント。Convoy のものを写した。Convoy の分はそのまま）。
- ライセンスは SIL Open Font License 1.1。本文は同じフォルダの `OFL.txt`。**配布するときはフォントと一緒に入れる**。
- `"engine:Name"` は `resources/fonts/` の `Name.ttf` / `Name-VF.ttf` / `Name.otf` を探す。それ以外はゲームのフォルダからのパス。

## まだ無いもの
- UIRect の親子（パネルの中にボタンを並べる、など）。今はどれも画面が起点。
- ボタン（マウス・パッドで選ぶ）・ゲージの塗り（fill）・9スライス。
- 画面の大きさを変えたときの確認（今の確認は 1920x1080 の画面だけ）。
- 3D の上に重ねる位置（頭の上の名前など）。

## 確かめ方（2026-10-30）
- 起動テストの絵で、右上の点数のパネル（黒の半透明）と黄色の "SCORE 0"、下の真ん中の日本語の操作の案内（影つき）が出る。
- 窓口で箱をコインに向けて "Fire" を押すと、点数が 1 → 6（BigCoin は 5 点）→ 7 に変わる。
