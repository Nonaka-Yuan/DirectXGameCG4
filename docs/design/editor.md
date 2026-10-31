# エディタ（Hierarchy・Inspector・Assets）

Debug でだけ出る ImGui のパネル。実行中の World を見て直す。Unity と同じ3枚に分けた（以前は "ECS" パネル1枚に一覧とインスペクタが縦に並んでいた）。
パネルの文字は ASCII だけ（ImGui のフォントは日本語を持たない）。

## 3枚のパネル
| パネル | 中身 |
|---|---|
| **Hierarchy** | シーンのファイル名、Save / Reload / + Entity / Colliders、システムの順番、**親子の木** |
| **Inspector** | 選んだエンティティの名前・部品（値はその場で効く）・プレハブの印・+ Component |
| **Assets** | ゲームとエンジンの resources/ にある物を種類ごとに（Prefab・Model・Texture・Font・Scene）。filter で絞れる |

- 3枚は**初めて出すときだけ** "Engine" パネルと同じ場所にタブで重ねる（imgui.ini に配置が無いときだけ。ユーザーが並べた配置は崩さない）。
- プレハブから出たものは、木でも Inspector でも水色。

## Hierarchy の木
- 木は Transform の `parent`（名前）から作る。親が無いか、親の名前が見つからないものが根。
- **ドラッグで親を変える**: 木の上に落とすとその子に、木の下の空いた所に落とすと親から外す。自分や自分の子孫の下には入れられない（輪になる）。
- **親を変えても画面の上の位置・向き・大きさはそのまま**（`Hierarchy::SetParent`）。
  新しいローカル = 今のワールド行列 × 新しい親のワールド行列の逆、を位置・回転・大きさに分け直す。
  行列 → クォータニオンは `MyMath::MakeRotateMatrix` の逆（行ベクトルの流儀なので、教科書の式の添え字が入れ替わる）。
  親の大きさが軸ごとに違い、しかも回っていると、ゆがみ（せん断）は表せないので、ぴったりには戻らない。
- 右クリック: Create child / Unparent / Save as prefab / Delete。
- **名前を変えると、その名前を親にしている子の `parent` も書き換える**（`Hierarchy::Rename`）。親は名前で指す決まりなので、書き換えないと子が親を見失う（今まではそうなっていた）。

## Assets
- 種類の見分け方は、データの置き方の決まりそのまま:
  プレハブ = `resources/prefabs/*.json`、シーン = `resources/scenes/*.json`、モデル = `resources/名前/名前.(glb|gltf|obj)`（MeshRenderer の `"model": "名前"` と同じ）、
  絵 = .png / .jpg / .dds など、フォント = .ttf / .otf。エンジンの物は `engine:` 付き（`engine:cube`・`engine:white1x1.png`・`engine:NotoSansJP`）。
- 一覧はパネルを初めて出したときと Refresh で読み直す（毎フレームはファイルを見ない）。
- **置く**: プレハブ・モデルをダブルクリックか、Hierarchy へドラッグ。カメラが見ている地面（y = 0）に置く。プレハブの高さはプレハブのまま、モデルは y = 0。木の上に落とすと、置いてからその子にする。
- **欄に落とす**: Inspector の文字の欄（model・texture・font・Shooter の prefab など）にドラッグすると、その参照の文字が入る。欄の名前は見ない（何でも入る）。
- **プレハブとして書き出す**: Hierarchy のエンティティを Assets へドラッグ（か右クリックの Save as prefab）。子・孫ごと `resources/prefabs/<名前>.json` に書き、置いてあったものをそのプレハブにつなぐ（`Prefab::SaveAsPrefab`）。同じ名前のファイルがあれば `名前_2`（上書きしない）。
- **シーンを開く**: シーンをダブルクリック。保存していない変更は捨てて、更新の頭で読み直す。以後の Save はそのファイルへ。

## 何をその場でして、何を予約するか
- その場: 値の書き換え・作る・置く・親を変える・名前を変える・プレハブを書き出す（どれも GPU の物を捨てない）。
- 予約（次の更新の頭）: 消す・部品を外す・読み直し・シーンを開く（GPU の物を捨てるので。パネルを描くのは描画の後で、その場で消すと、もう GPU に積んだ描画が消えた物を指す）。

## 窓口から（マウスを使わずに確かめる）
ImGui をマウスで自動操作すると、ドラッグと解釈されてドックが崩れ imgui.ini に残る。なので、エディタの操作は窓口の命令でもできるようにしてある。
| 命令 | 中身 |
|---|---|
| `entity.parent {name, parent?}` | 親を変える（位置はそのまま） |
| `entity.rename {name, to}` | 名前を変える（子の parent も） |
| `asset.list` / `asset.place {kind, reference}` | Assets の一覧・置く |
| `prefab.save {name}` | プレハブとして書き出す |
| `scene.open {path}` | シーンを開く |
| `editor.select {name}` / `editor.focus {panel}` | 選ぶ・パネルのタブを前に出す |
| `screenshot {path, editor: true}` | **ImGui のパネルも入った**ウィンドウの中身を撮る |
`entity.get` は `worldPosition`（画面の上の位置）も返す。

## Game ビューと Debug ビュー（Tab）・クリックで選ぶ・ギズモ（2026-10-31）
「Game」パネルの上で **Tab** を押すと切り替わる（絵の上にマウスがあるか、Game パネルを選んでいる間。文字を打っている間は効かない）。
| | Game ビュー | Debug ビュー |
|---|---|---|
| カメラ | ゲームのカメラ（シーンの Camera） | エディタの自由なカメラ（シーンには保存しない） |
| キー・マウス | ゲームへ | カメラとギズモへ。**ゲームには何も押していないことにする**（PlayerInput が読まない。窓口の `input.press` は効く） |
| 編集 | Hierarchy・Inspector だけ | ＋ 絵をクリックで選ぶ・ギズモで動かす・回す・伸ばす |
ゲームの更新はどちらでも回る（Unity の Scene ビューで、遊びながら直すのと同じ）。

**Debug ビューの操作（Unity の Scene ビューと同じ）**
- 右ボタンを押したまま: マウスで見回す、WASD で前後左右・Q / E で下 / 上（Shift で3倍）。右ボタン中のホイールで飛ぶ速さ。
- 中ボタンのドラッグ: 画面と平行に動かす。ホイール: 前後に寄る。F: 選んだ物へ寄る。
- W / E / R（右ボタンを押していないとき）: 移動 / 回転 / 拡大の道具。絵の左上の帯でも切り替えられる。World / Local でギズモの軸（拡大はいつも自分の軸）。
- Ctrl を押しながら動かすとスナップ（0.5 ずつ・15 度ずつ・0.1 倍ずつ）。
- クリック: その点の物を選ぶ。**同じ点をもう一度クリックすると奥の物へ**（重なった物を選び分ける）。何も無い所で外す。選んだ物はモデルを囲む黄色の箱で示す。

**作り**
- 状態（どちらのビューか・自由なカメラの位置と向き）は `ECS/EditorView`。ImGui に依存しないので、RenderSystem・PlayerInput・窓口が読める。切り替えと操作は `SceneEditorGizmo.cpp`（Debug だけ）。
- **RenderSystem は Debug ビューのとき、ゲームのカメラではなく自由なカメラで描く**（部品の値は変えない）。初めて Debug ビューにしたときは、ゲームのカメラの位置と向きから始める。描いた「ビュー・射影」を `EditorView::SetLastMatrices` に残し、クリックの光線とギズモはそれを使う（画面に出ている絵と同じ行列）。
- **クリックで選ぶ**: 画面の点を、ビュー×射影の逆で近い面と遠い面に戻して光線にする → `RenderSystem::Pick` が、描いているモデルを先に囲む箱で絞り、**モデルの三角形**（Möller–Trumbore）に当てて近い順に返す。頂点は `Model::GetModelData()`（読んだときの CPU 側の頂点。アニメーションで動いた形とはずれる）。光線はモデルのローカルへ移して当てる（向きの長さをそろえないので、ローカルの t がそのままワールドの距離）。
- **ギズモ**は ImGuizmo（`project/externals/ImGuizmo/`、MIT。Debug だけビルド）。エンジンの行列は行ベクトルの流儀（4行目が位置）で、ImGuizmo も同じ並び（要素 12〜14 が位置）なので、そのまま渡せる。動かした結果のワールド行列は `Hierarchy::SetWorldMatrix` で親から見た値に直して Transform に書く。
- ギズモの絵は「Game」パネルの絵の上に重ねる。エンジンが絵を置いた直後に `IGame::DrawGameViewOverlay` → いちばん上のシーンの `DrawGameViewOverlay` を呼ぶ。
- **ImGuizmo は「ImGui のほかの物の上ではない」ときだけ掴み始める**（`!IsAnyItemHovered()`）。エンジンは絵の上のクリックを見えないボタンで受け止めている（パネルが掴まれて動かないように）ので、そのままだとギズモが掴めない（2026-10-31 に「引っ張っても動かない」で見つけた）。
  そこで、前のフレームでギズモの上にマウスがあった・動かしていたら（`IGame::GameViewOverlayWantsMouse`）、エンジンはそのフレームだけボタンを置かず、代わりに「Game」パネルを動かせなくする（`NoMove`）。
- 自由なカメラの速さは「1回の描画あたり」（ゲームの時間ではないので、60fps の決まりの外）。

**窓口から**: `editor.view {mode}`・`editor.camera {position, yaw, pitch}`・`editor.pick {x, y}`（0〜1。クリックと同じ）・`editor.tool {tool, local}`。台本 `editor_pick` で、選ぶ・奥へ移る・空で外す、を確かめている。マウスでつかんで動かす手触りは、ユーザーが確かめる。

## まだ無いもの
- 元に戻す（Undo）。ギズモで動かす前の値に戻せない。
- UI（UIRect）・カメラ・光など、モデルの無い物をクリックで選ぶ（Hierarchy で選ぶ）。
- 向きを示す立方体（ImGuizmo の ViewManipulate）。
- 複数を選ぶ・コピー。
- 木の中で並び順を変える（今は World に入った順）。
- ファイルを見張って Assets を自動で読み直す。

## 確かめ方（2026-10-30）
窓口から: Crate を Box の子にしてもワールドの位置は [2, 0.4, 3] のまま、Box を +1 動かすと Crate も +1、外してもその場に残る。Box を Player に改名すると BoxNose の parent も Player。
Coin とエンジンの cube を置くとカメラが見ている所（z = 1.284）に出る。cube と子を Pillar として書き出すと、シーンには `{"name":"Pillar","prefab":"Pillar"}` だけが書かれる。
`screenshot {editor: true}` で、Hierarchy の木（BoxNose が Box の下）・Inspector・Assets の見た目を確かめた。
