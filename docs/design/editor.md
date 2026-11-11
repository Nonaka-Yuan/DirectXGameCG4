# エディタ（Hierarchy・Inspector・Assets）

Debug でだけ出る ImGui のパネル。実行中の World を見て直す。Unity と同じ3枚に分けた（以前は "ECS" パネル1枚に一覧とインスペクタが縦に並んでいた）。
画面の言葉は「操作は日本語・データの名前とパネルの名前は英語」（下の「画面の言葉」）。

## スクリプトを開く・作る
- Inspector の C# の部品の見出しの「開く」、Assets の Script のダブルクリック、File →「新しいスクリプト...」（ひな形を作って開く）。Assets の Script を Inspector へドラッグすると部品として足す。
- **「+ 部品を足す」の「新しいスクリプト...」** は、作って開いて、ビルドが終わったら選んでいるエンティティへ自動で付ける（Unity の Add Component → New Script と同じ）。待っている間は Inspector に出て「付けない」でやめられる。ビルドの失敗は直して保存すればまた待つ。付いたことは元に戻せる（Ctrl+Z）。窓口は `editor.new_script {name, script}`。
- ビルドが終わると C# の入れ替えでシーンを作り直し、エンティティの番号が変わる。なので付ける先は**名前で**覚え、付けたら選び直す（保存していない値は入れ替えでも残る。元に戻すの履歴は入れ替えで消える）。
- 開くのは Windows で `.cs` に関連付けられたアプリ（`ShellExecute`）。開けなければ scripts フォルダを開く。
- 中身は `Scripting/ScriptFiles`。部品の名前からファイルを探すときは、ファイルの名前 → 中の `class 名前` の順。新しいスクリプトは、Debug なら実行中の入れ替えがビルドして部品になる。

## 画面の言葉（2026-11-03 にユーザーと決めた）
| 日本語にする | 英語のまま |
|---|---|
| メニューの中身・ボタン・確認の小窓・説明（ツールチップ）・見出し | パネルの名前（Hierarchy・Inspector・Game・Assets・Effect Editor…）とメニューバーの見出し（File / Scene / Effect） |
| インスペクタの欄の名前（「位置」「寿命」）。マウスを乗せると説明と **JSON のキー** | データの名前: 部品の名前（Transform）・システムの名前・JSON のキー・エンティティの名前 |
| | ログ・窓口の返事・元に戻すの手順の名前（検索や道具が読むため） |
- **フォントは全部 Noto Sans JP**（`EwanEngine/resources/fonts/`。ゲームの UI と同じ）。ImGui 1.92 は使った字だけをその場で読み込むので、日本語の字を前もって積まない（字の範囲も指定しない）。可変フォントは ImGui では既定の太さで出るので、`RasterizerMultiply` で少し濃くしている（`Debug/ImGuiManager.cpp`）。
- **文字の大きさ**は Engine パネルの「文字の大きさ」（12〜28）。`imgui.ini` の `[EwanEditor][Settings]` に覚える。
- **欄の日本語の名前と説明は `ECS/EditorLabels` の表1つ。** 部品の名前とキーで引く。SceneEditor が部品ごとに `EditorLabels::ComponentScope` を作り、その間の `Label(key)` / `Help(key)` がその部品の表を引く。自動の欄（`JsonInspector`）も、部品の `Inspect` も同じ表。**部品にキーを足したら表にも足す**（無ければキーのまま出るだけ）。C# の部品のフィールドはキーのまま。
- ImGui の ID はキーで決める（`"位置###position"`）。名前を直しても欄の状態は変わらない。パネルも `"表示名###ID"` にすれば ID を保ったまま名前を変えられる（今は英語のまま）。
- データの値そのもの（`"add"`・`"sphere"`・`"camera"` など、JSON に書く文字）は英語のまま選ばせる。意味は説明に日本語で書く。

## 3枚のパネル
| パネル | 中身 |
|---|---|
| **Hierarchy** | シーンのファイル名、Save / Reload / + Entity / Colliders、システムの順番、**親子の木** |
| **Inspector** | 選んだエンティティの名前・部品（値はその場で効く）・プレハブの印・+ Component |
| **Assets** | ゲームとエンジンの resources/ にある物を種類ごとに（Prefab・Model・Texture・Font・Scene）。filter で絞れる |

- Inspector で部品を描く間、`InspectContext` に World と選んだエンティティが入る（引数の無い `Inspect()` がシーンのほかの物を読むため。Collider のレイヤーの一覧・CharacterBody の警告）。読むだけにする。
- 「+ 部品を足す」で付けた部品は、入れる前に `OnAddedInEditor` を1回呼ぶ（人が付けたときだけの初めの値。ファイルを読んだときの既定値は変えない）。今これを使うのは Collider（押し離す形で始める。`docs/design/collision.md`）。
- 選んでいるエンティティの当たり判定は、いつも線で出る（`docs/design/collision.md` の「形を線で見る」）。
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
- **外のファイルを取り込む**（2026-11-08、ユーザーと決めた）: エクスプローラーからパネルへ落とすと `resources/` へコピーする（`ECS/AssetImport`。ImGui にも World にも依存しない）。
  - 受け口は `WinApp` の `WM_DROPFILES`（`DragAcceptFiles` は ImGui のある構成だけ）。パスと落とした場所を貯め、Assets が毎フレーム取りに来る。**前のフレームの Assets パネルの上に落ちた物だけ取り込む**（Game ビューに誤って落としても何もしない）。落とした場所はクライアント領域の座標なので、メインのビューポートの位置を足して ImGui の座標にする。
  - 置き場所は拡張子で決める（モデル `resources/名前/名前.拡張子`・音 `sounds/`・絵 `textures/`・フォント `fonts/`）。データの置き方の決まりに合わせ、取り込んだらすぐ名前で呼べるようにするため。
  - 同じ名前があればモーダルで **上書き / 別の名前（`名前_2`。プレハブの書き出しと同じ付け方）/ やめる**。黙って上書きしない。上書きしたモデルは `InvalidateEcsModel` で RenderSystem の分身に読み直させる。絵とフォントは TextureManager・UISystem が覚えたままなので、開き直すまで前の物（ログで知らせる）。
  - `.gltf` の `buffers` / `images` の `uri` と、`.obj` の `mtllib` と `.mtl` の `map_*` の絵は、モデルのファイルからの相対の場所のまま一緒に写す（名前を変えても参照は変わらない）。埋め込み（`data:`）・絶対パス・`..` で外を指す物は写さない。
  - 窓口の `asset.import` も同じ道を通る（同じ名前のときは聞かずに `conflict` に従う。台本は `root` で `logs/` の下を `resources` の代わりにする）。
- **シーンを開く**: シーンをダブルクリック（画面の上の Scene メニューからも）。保存していない変更があれば先に「Save / Don't Save / Cancel」を聞き、新しい EcsScene として開く。再生中なら再生したまま移る（`docs/design/scenes.md`）。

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
| `scene.open {name}` か `{path}` | シーンを開く（`unsaved`・`fade`。`docs/design/scenes.md`） |
| `editor.select {name}` / `editor.focus {panel}` | 選ぶ・パネルのタブを前に出す |
| `screenshot {path, editor: true}` | **ImGui のパネルも入った**ウィンドウの中身を撮る |
`entity.get` は `worldPosition`（画面の上の位置）も返す。

## Game ビューと Debug ビュー（Tab）・クリックで選ぶ・ギズモ（2026-10-31）
「Game」パネルの上で **Tab** を押すと切り替わる（絵の上にマウスがあるか、Game パネルを選んでいる間。文字を打っている間は効かない）。
| | Game ビュー | Debug ビュー |
|---|---|---|
| カメラ | ゲームのカメラ（シーンの Camera） | エディタの自由なカメラ（シーンには保存しない） |
| キー・マウス | ゲームへ | **キーとパッドはゲームへ**（2026-11-09 から）。マウスはカメラとギズモ。**右ボタンを押して飛んでいる間だけ**、キーはカメラの物で、ゲームには何も押していないことにする（`EditorView::IsEditorUsingKeys`。窓口の `input.press` はいつも効く） |
| 編集 | Hierarchy・Inspector だけ | ＋ 絵をクリックで選ぶ・ギズモで動かす・回す・伸ばす |
ゲームの更新はどちらでも回る（Unity の Scene ビューで、遊びながら直すのと同じ）。

**Debug ビューの操作（Unity の Scene ビューと同じ）**
- 右ボタンを押したまま: マウスで見回す、WASD で前後左右・Q / E で下 / 上（Shift で3倍）。右ボタン中のホイールで飛ぶ速さ。
- 中ボタンのドラッグ: 画面と平行に動かす。ホイール: 前後に寄る。
- 絵の左上の帯: 移動 / 回転 / 拡大の道具・World / Local（ギズモの軸。拡大はいつも自分の軸）・**寄る**（選んだ物の手前へ）・**視錐台**（2026-11-11。ゲームのカメラに映る範囲を水色の線で出す。Game ビューではこの外の物を描かない＝視錐台カリング、`docs/design/rendering.md`）。
- **道具と「寄る」はボタンだけ**（2026-11-09 に W / E / R / F のキーをやめた。ユーザーと決めた）。Debug ビューでもゲームを操作できるようにするため（W はゲームの前進）。エディタのキーで残るのは Tab（ビューの切り替え）と、右ボタンを押している間の WASDQE。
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
- **視錐台の線**（`SceneEditor::DrawGameCameraFrustum`）: 正規化された座標の箱（x, y が -1〜1、z が 0〜1）の 8 つの角を、ゲームのカメラの「ビュー × 射影」の逆で戻して線でつなぐ（クリックの光線と同じ考え方）。射影は描画と同じ作り方（縦横比は今の画面）なので、描画の射影と同じ形になる。遠い面は `farZ`（既定 1000）のままだと遠すぎて見えないので 30 で切って見せる。入り切り（`showGameFrustum_`）はエディタの一時的な状態で、シーンには保存しない。
- 自由なカメラの速さは「1回の描画あたり」（ゲームの時間ではないので、60fps の決まりの外）。

**窓口から**: `editor.view {mode}`・`editor.camera {position, yaw, pitch}`・`editor.pick {x, y}`（0〜1。クリックと同じ）・`editor.tool {tool, local}`。台本 `editor_pick` で、選ぶ・奥へ移る・空で外す、を確かめている。マウスでつかんで動かす手触りは、ユーザーが確かめる。

## 向きを示す立方体（2026-10-31）
Debug ビューの右上。今どちらを向いているかを示し、**面・角・辺をクリックするとその向きへ**（真上・正面など）、ドラッグで回す。回る中心は選んだ物（無ければ前方 8）。
ImGuizmo の `ViewManipulate` が自由なカメラのビュー行列を直接書き換えるので、ワールド行列に戻して位置と向き（yaw / pitch）を取り出し、自由なカメラに写す（ロールは持たない）。
ギズモと同じく、立方体の上ではエンジンが絵の上のクリックを受け止めない（`GameViewOverlayWantsMouse`）。立方体の上のクリックでは物を選ばない。

## 元に戻す / やり直す（2026-10-31）
**Ctrl+Z で戻す、Ctrl+Y か Ctrl+Shift+Z でやり直す**（Hierarchy の Undo / Redo のボタンでも。ボタンに次の手順の名前が出る）。文字を打っている間は ImGui の文字の取り消しに任せる。
| 戻せる操作 | 残し方 |
|---|---|
| ギズモで動かす・回す・伸ばす | 掴んでから離すまでで1つ |
| Inspector の値・名前・部品の付け外し | 欄をいじっている間（ドラッグ・文字）で1つ。1フレームで終わる変更（チェック・一覧・部品を足す）はすぐ1つ。名前は子の parent も一緒に |
| 親を変える・外す・プレハブとして書き出す | 1つ（書き出したファイルは戻しても残る。戻すとプレハブとのつながりが切れる） |
| 作る（+ Entity・子を作る・置く・プレハブを出す） | 1つ（プレハブの部品も一緒） |
| 消す（子・孫・プレハブの部品ごと） | 1つ |
窓口の編集の命令（`entity.set` など）も残す（台本 `editor_undo` で確かめる）。

**作り（`ECS/EditorHistory`。ImGui に依存しない）**
- **変える前と後のエンティティを、保存と同じ形（部品の JSON）で写しておく**方式。戻す＝前の写しを当て直す（無い部品は外し、足りない部品は付ける）、作ったのを戻す＝消す、消したのを戻す＝写しから作り直す。
- 作り直すとエンティティの番号が変わる。**残りの手順の中の古い番号を新しい番号に付け替える**ので、消して戻した物に、その前の手順（色を変えた、など）も戻せる。
- 部品を外す・消す・作るがあるので、**戻すのは更新の頭**（Ctrl+Z は予約して ApplyPending で）。窓口の `editor.undo` はもともとフレームの頭で動くので、その場で戻す。
- 写しは小数を保存と同じく丸めてから比べる（端数だけの違いを「変えた」と見なさない）。何も変わっていなければ残さない。最大 200 手順。
- **ゲームの更新で変わった値（動いた位置など）は手順に入らない。** 戻すと、その手順の前の値に戻る（いじっている間に動いた分も戻る）。
- シーンを読み直す・開く・C# を入れ替えると履歴は空になる（番号が全部変わるため）。
- 作り直した物は World の最後に入る（Hierarchy の並びが変わる）。

## 再生・一時停止・コマ送り・停止（2026-11-01・`ECS/PlayMode`）
TomoEngine の Play Mode を参考にした。Unity と同じく、**Debug で起動したら止まって始まる**（編集してから再生する）。
| 操作 | ボタン（Game パネルの上の帯の真ん中。アイコン） | キー | 窓口 |
|---|---|---|---|
| 再生（編集中なら今のシーンを写してから。一時停止中なら続きから） | Play | Ctrl+P | `play.start` |
| 一時停止 | Pause | Ctrl+Shift+Space（2026-11-09 に Ctrl+Shift+P から移した。そちらはコマンドパレット） | `play.pause` |
| コマ送り（一時停止中に更新1回） | Step | Ctrl+Alt+P | `play.step {seconds?}` |
| 停止（再生する前の写しへ戻す） | Stop | Ctrl+P | `play.stop` |
| 持ち帰り（選んだ物の Transform を停止の戻り先へ写す） | Keep | Ctrl+K | `play.keep {name?}` |
- ボタンは Game パネルの絵の上の帯（`IGame::DrawGameViewToolbar`。絵に重ねないので、ギズモやクリックで選ぶのとぶつからない）。並びは Unity / TomoEngine と同じ 再生・停止・持ち帰り・一時停止・コマ送り。アイコンは ImGui のフォントに無いので三角・四角・棒で描く。今の状態のボタンは青く光り、使えないボタンは薄くなる。帯の右に描画の FPS（ImGui が均して数えた値）と、前の描画で描いた三角形の数（2026-11-11。`RenderSystem::GetLastTriangles`。Game ビューはカリングの後の数、Debug ビューは全部。布は数えない。窓口の `render.stats` の `triangles` と同じ値）。
- 再生中は絵を水色、一時停止中は黄色の枠で囲む（いじった値が停止で戻ることが分かるように）。今の状態は `play.state`。
- **止めている間（編集中・一時停止）は、ゲームを進めないシステムだけ回す**（`ISystem::RunsWhileStopped`: Transform・Camera・Render・UI・Collision（形だけ））。入力・動き・当たり・C# の Behaviour は回らない。Render の中のアニメーションと雲も `World::IsSimulating` で止める。
- **停止は World を消して、写しから同じ番号で作り直す**（`World::CreateWithId`）。番号が同じなので、描画の分身（モデル）は読み直さず、再生する前の「元に戻す」の履歴もそのまま使える。再生中に積んだ手順は外す（`EditorHistory::BeginPlayMark` / `EndPlayMark`）。再生中に戻す・やり直すをしたら、つじつまが合わないので履歴を捨てる。
- **再生と停止は構造を変えるので、予約して更新の頭で行う**（ボタンとキー。窓口の命令はもともとフレームの頭で動くのでその場で）。
- **再生中は保存しない**（Save のボタンが押せない。窓口の `scene.save` はエラー）。走った後の位置・出た物・消えた物が焼かれると、次に開いたときに壊れている。
- 持ち帰れるのは Transform だけ。再生中に出た物は戻り先に居ないので持ち帰れない。TomoEngine は K だけで持ち帰るが、ここでは再生中のゲームのキーとぶつからないよう Ctrl+K。
- エディタの無い構成（Development / Release）・自動テスト・起動テストは、開いたら再生から始める（`EcsScene::playOnOpen_`）。シーンを読み直したら写しは捨てて、編集中から（再生から始める構成なら、また再生）。
- 止めた直後は Transform がまだ回っていないので、窓口の `entity.get` に `worldPosition` が無い（次の更新で出る）。
- 台本 `play_stop` で確かめる（止めている間は Wall に埋めても押し出されない・再生で押し出される・停止で戻る・空中で一時停止すると落ちない・コマ送りで着地・Keep は残り、再生中に作った物は消える・再生中は保存できない）。

## UI パネル（2026-11-09）
UI だけを描いた絵の上で、UI を選ぶ・動かす・伸ばす（Figma / Unity の Rect Tool と同じ形）。中身と決めたことは `docs/design/ui_editor.md` の「② で作った形」。
- パネルは `SceneEditorUI.cpp`（`SceneEditor::DrawUIPanel`）。描くのは `EcsScene::Draw` の最後に `SceneEditor::RenderUIPreview`。操作の中身は `UIEdit`（ImGui に依存しない）。
- 選んでいる物は 1 つ（Hierarchy・Inspector・Debug ビューと同じ `selected_`）。

## パネルの出し入れ（2026-11-09・`Debug/EditorPanels`）
- パネルを描く所は `ImGui::Begin(name)` の代わりに **`EditorPanels::Begin(name)`**。閉じていれば false を返して窓を作らない（**false のときは End を呼ばない**）。新しいパネルを足すときもこれを使う（使わないと閉じられず、Window メニューにもパレットにも出ない）。
- 初めて `Begin` を呼んだときに表に載る。閉じていても毎フレーム呼ぶので、閉じたパネルも表に残り、Window メニューとパレットに並ぶ。Game だけは閉じられない（`closable = false`。ゲームの絵の置き場）。
- 開いているかは imgui.ini の `[EwanPanels][Open]` に覚える（窓の並びと同じファイル。✕ で閉じたら次に起動しても閉じたまま）。
- Assets を閉じている間に落とされたファイルは取り込まずに捨てる（開いたときに古い落とし物を取り込まないように）。
- **配置のテンプレ**（2026-11-09。ユーザーと決めた）: Window の「今の配置をテンプレにする」で、imgui.ini の **[Window]・[Docking]・[EwanPanels] だけ**を `project/EwanEngine/resources/templates/editor_layout.ini` に書く（エンジンに1つ。どのゲームでも同じ配置にし、git に入れて別の PC・CI でも同じに）。文字の大きさ（[EwanEditor]）は好みなので入れない。
  **チームで共有するので、配置を変えたときだけ差分が出るように書く**: 窓はパネルの表に載っている物とドックスペースの土台・エフェクトエディタだけ（その人がたまたま開いた窓・もう無いパネル・別のゲームのパネルは入れない）、「最後に使った日」（LastUsed）の行は入れない。同じ配置なら何度保存しても同じ中身になる（2026-11-09 に確かめた）。
  各自の配置・開いているパネル（imgui.ini）と前回のシーン（editor_scenes.json）は .gitignore 済みで、人ごとに持つ。共有するのはテンプレだけなので、**テンプレを変えるのは決めた1人**にする（2人が別々に保存すれば、同じファイルを書くのでぶつかる）。画面の大きさが違う人が保存すると、位置と大きさの数が変わる。
  「テンプレの配置に戻す」は、それを `ImGui::LoadIniSettingsFromMemory` で読む。**読むのはフレームの間（NewFrame の前）**（`EditorPanels::ApplyLayoutRequests`。Application が呼ぶ）。今ある窓にも位置とドッキングが当たる。
  imgui.ini が無いゲームを初めて開いたときもテンプレで始める（最初の NewFrame の前に読む）。テンプレが無ければ、前のとおり `BuildDefaultDockLayout`（左に Game・右に全部）。
  窓口は `editor.layout {save?, restore?}`、パレットは「テンプレの配置に戻す」「今の配置をテンプレにする」。
- 窓口: `editor.panel {name?, open?}`（一覧・開く・閉じる）。`editor.focus {panel}` は閉じていれば開いてから前に出す。エフェクトエディタは自分で出し入れを持つ（`effecteditor.show`）。

## コマンドパレット（2026-11-09・`Debug/CommandPalette`）
P で開いて、打って絞り、Enter で実行する。TomoEngine のパレット（`CommandPaletteWindow`・`ImGuiManagerPalette`）と見比べて作った（ユーザーと決めた）。

| 決めたこと | 中身・なぜ |
|---|---|
| 開くキー | **P だけ**（ユーザーの希望）。文字を打っている間と、**再生中**（Debug ビューでもゲームがキーを読むので、ビューによらない）は開かない（ゲームが P を使うかもしれない）。どこでも開けるのは **Ctrl+Shift+P**（TomoEngine・VSCode と同じ）。前は Ctrl+Shift+P が一時停止だったので、一時停止を Ctrl+Shift+Space へ移した |
| 並べる物 | パネルとエディタの命令（ファイル・再生・編集・表示・エフェクト・エンジン）と、打っているときは手引きの章。エンティティ・シーン・素材・窓口の命令を打って呼ぶのは、まだ入れない（ユーザーと決めた） |
| 並べ方 | TomoEngine と同じ点の付け方（頭から当たる > 区切りの後 > 途中）。空白で区切った語は全部当たる物だけ。見える名前で当たる物を id・分類より上に。最近使った 12 個は上へ（このプロセスの間だけ覚える） |
| 見た目 | 画面の上の真ん中に重ねる。右に同じことをするキーと分類 |

- **命令は表**（`CommandPalette::Command`: id・見える名前・分類・キー・run・enabled）。エンジンの分（ゲームを作り直す）と、パネル・手引きの章は CommandPalette が作る。ゲームの分は持ち主の DataDrivenGame が `Register(this, ...)` で足し、Finalize で `UnregisterOwner(this)`。
- **実行はフレームの頭**（`RunPending`。窓口の命令と同じ所）。選んだ瞬間は ImGui を描いている途中なので、構造を変える命令（再生・停止・元に戻す）をそこで走らせない。
- **中身はなるべく窓口の命令を呼ぶだけ**（`CommandPalette::Remote` / `Call`）。エディタの操作は窓口の命令にもしてある（「窓口から」）ので、同じ処理を通る。
- ただし**保存の確認が要る物（新しいシーン・開く・別名で保存）はメニューと同じ窓を開く**。窓口の `scene.new` などは確認せずに今の変更を捨てるため。SceneMenu はシーンを切り替えるたびに作り直されるので、頼みは static（`SceneMenu::RequestFromOutside`）に置き、次に描く SceneMenu が受ける。
- 命令の表と実行は ImGui が無くても動く（Development の台本 `command_palette` で、`palette.list` と `palette.run` を確かめる）。描くのは Debug だけ。
- 窓口: `palette.list {query?}`（パレットと同じ絞り方と並び）・`palette.run {id}`・`palette.show {visible?, query?}`（絵を撮る用）。
- 失敗した命令は、ログ（`[Palette]`）と、次に開いたパレットの下の行に出る。

## まだ無いもの
- コマンドパレットで、エンティティを選ぶ（@）・シーンを開く・素材を置く・窓口の命令を引数ごと打つ（TomoEngine の `/`）。
- UI（UIRect）・カメラ・光など、モデルの無い物をクリックで選ぶ（Hierarchy で選ぶ）。
- 複数を選ぶ・コピー（Ctrl+D）。
- 木の中で並び順を変える（今は World に入った順）。
- ファイルを見張って Assets を自動で読み直す。

## 確かめ方（2026-10-30）
窓口から: Crate を Box の子にしてもワールドの位置は [2, 0.4, 3] のまま、Box を +1 動かすと Crate も +1、外してもその場に残る。Box を Player に改名すると BoxNose の parent も Player。
Coin とエンジンの cube を置くとカメラが見ている所（z = 1.284）に出る。cube と子を Pillar として書き出すと、シーンには `{"name":"Pillar","prefab":"Pillar"}` だけが書かれる。
`screenshot {editor: true}` で、Hierarchy の木（BoxNose が Box の下）・Inspector・Assets の見た目を確かめた。
