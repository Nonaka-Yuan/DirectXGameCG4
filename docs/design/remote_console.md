# 外からの操作の窓口・画面の取り込み・起動テスト

動いているエンジンを、止めずに外から読む・変える・確かめるための仕組み。Debug / Development だけに入る（Release では何もしない）。
参考: TomoEngine の RemoteConsoleService（MCP 連携）。

## なぜ要るか
- エンジンを閉じて、ビルドして、起動して、目で見る、の往復を減らす。
- Claude はキー入力や画面のスクリーンショットでは確かめにくい（ユーザーの操作と混ざる・撮れない）。窓口なら、OS の入力にも画面にも触らずに確かめられる。
- 起動テストは、毎回同じ手順で「起動して N フレーム回って問題が 0」を確かめる。CI や作業の最後の確認に使う。

## 形
```
Claude Code ── MCP (stdio) ── project/tools/ewan/mcp.mjs ──┐
人・スクリプト ── node project/tools/ewan/ewanctl.mjs ───────┼── \\.\pipe\ewanengine（1行1JSON）
                                                            ▼
                                     RemoteConsole（EwanEngine/Debug/RemoteConsole.*）
                                       パイプのスレッド: 行を切り出して列に積むだけ（エンジンに触らない）
                                       メインスレッド: フレームの頭で Poll() → 登録表の命令を実行して答える
```
送る: `{"id":1,"cmd":"entity.get","args":{"name":"Box"}}`
返る: `{"id":1,"ok":true,"result":{...}}` / `{"id":1,"ok":false,"error":"..."}`

## 決まり
- **命令はフレームの頭（ゲームの更新より前）でだけ実行する。** ここは「構造を変えてよい所」なので、エンティティの作成・部品の付け外しをその場でしてよい。消すのは予約（更新の最後）。
- **命令は名前の登録表に載せる**（`RemoteConsole::Register(name, description, handler)`）。エンジンの分は `Framework/EngineCommands.cpp`、シーンの分は `ECS/EcsSceneCommands.cpp`（EcsScene が入るときに載せ、出るときに外す）。新しい命令もここへ足す。
- **すぐ答えられない命令**（何フレーム待つ・画面を取り込む）は、ハンドラが `nullopt` を返し、あとで `RemoteConsole::Complete` / `Fail` で答える。
- ハンドラで例外が出ても（引数の形が違う、など）エンジンは止めず、その命令だけがエラーで返る。
- **入力は OS を通さない**。`input.press` は `InputCommand` の入力元に足すだけ。人の操作と混ざらず、何秒（何回の更新）押すかも決まる。判定（押した瞬間・ダブルタップ）は人の入力と同じ道を通る。

## 命令
| 命令 | args | 中身 |
|---|---|---|
| `help` | | 命令の一覧と説明 |
| `ping` | | エンジン名・ゲーム名・フレーム数 |
| `stats` | | フレーム数・問題の数・SRV の使用数・前のフレームのリングの使用量・テクスチャ数 |
| `log.tail` | `{lines}` | 最近のログ |
| `problems` | | 起動してからの「問題」（`ReportProblem` で出た物） |
| `screenshot` | `{path, editor?}` | ゲームの最終の絵（ポストエフェクトの後、ImGui なし）を PNG に書く。`editor: true` なら ImGui のパネルも入ったウィンドウの中身。絶対パスを返す |
| `frame.wait` | `{frames}` | N フレーム描いてから答える（押してから待って撮る、の間に挟む） |
| `quit` | | ×ボタンと同じく普通に閉じる |
| `scene.get` / `scene.save` / `scene.reload` | | シーンの JSON・保存・読み直し |
| `entity.list` / `entity.get` | `{name}` か `{id}` | エンティティの一覧・中身 |
| `entity.set` | `{name, component, value}` | 部品の値を一部だけ変える（merge patch） |
| `entity.add` / `entity.remove` | `{name, component, value?, editor?}` | 部品の付け外し。`editor: true` で、Inspector の「+ 部品を足す」と同じ初めの値から（Collider は押し離す形） |
| `entity.create` / `entity.destroy` | `{name, components}` / `{name}` | エンティティを作る（シーンの JSON と同じ形）・消す（子とプレハブの部品も） |
| `prefab.list` / `prefab.spawn` | `{prefab, name?, position?, rotation?}` | プレハブの一覧・出す（`rotation` は度） |
| `prefab.save` | `{name}` | 子ごとプレハブとして書き出し、つなぐ |
| `entity.parent` / `entity.rename` | `{name, parent?}` / `{name, to}` | 親を変える（位置そのまま）・名前を変える（子の parent も） |
| `asset.list` / `asset.place` | `{kind, reference}` | エディタの Assets の一覧・カメラが見ている所に置く |
| `asset.import` | `{paths, conflict?, root?, fresh?}` | 外のファイルを `resources/` へ取り込む（Assets へ落とすのと同じ）。`conflict` は `skip`（既定）/ `overwrite` / `rename`。`root` は `logs/` の下だけ（台本用。`fresh` で先に空にする）。結果は1つずつ `status`・`destination`・`reference`・`files` |
| `scene.open` | `{name}` か `{path}`、`unsaved?`・`fade?` | 別のシーンを開く（再生中は再生したまま移る） |
| `scene.list` / `scene.state` | | シーンの一覧（今・起動・最近。`names` は名前だけの並びで、台本の `contains` で確かめる）／今のシーンの名前・`dirty`・再生の状態 |
| `scene.new` / `scene.save_as` | `{name}` | 基本の形で作って開く／別名で保存 |
| `scene.startup` | `{name?}` | 起動シーン（`game.json`）を読む・書く |
| `game.list` | | `Games/` のゲームと、開いているゲーム |
| `game.open` | `{name}` | 別のゲームを開く（ゲームを作り直す。保存の確認はしない） |
| `game.new` | `{name, open?}` | `Games/<name>/` をひな形で作る（`open` で開く。`docs/design/games.md`） |
| `gamestate.get` / `gamestate.set` / `gamestate.clear` | `{key?}` / `{key, value}` | シーンをまたぐ値（`docs/design/scenes.md`） |
| `editor.select` / `editor.focus` | `{name}` / `{panel}` | エディタで選ぶ・パネルのタブを前に出す（閉じていれば開く。`screenshot {editor:true}` と組み合わせる） |
| `ui.rect` | `{name}` か `{id}`、`aspect?`、`shown?` | UI の解いた四角（基準の画素。縦 1080・左上が原点）と、見えているか・親が見つからないか・深さ・掛け合わせた拡大（`scale`）と不透明度（`opacity`）。Image があれば塗りを当てた四角（`fill`）、Button があれば状態（`button`: normal / hover / pressed / disabled / selected）、流れている動きがあれば名前（`motions`）、UIStates があれば今の状態（`state`）。`aspect` を渡すと、その縦横比の画面での答え。`shown: true` で、状態を重ねた見た目の値で解く（描く四角。`imageColor` / `labelColor` も） |
| `ui.pick` | `{x, y, again?, aspect?}` | UI パネルでクリックしたのと同じに選ぶ（基準の画素。`again` で同じ点の奥の物） |
| `ui.drag` | `{name, handle, dx, dy, grid?, guides?, keepAspect?, aspect?}` | UI パネルでつかんで動かした / 伸ばしたのと同じ（handle は move / left / right / top / bottom / top-left など。元に戻せる）。新しい四角と吸い付いた線を返す |
| `ui.anchor` | `{name, x, y, match?, aspect?}` | アンカーのプリセット（x は left / center / right / stretch、y は top / middle / bottom / stretch） |
| `ui.create` | `{kind, parent?}` | UI のひな形を作る（panel / image / text / button / gauge） |
| `ui.view` | `{aspect?, zoom?, pan?, background?, color?, snapGrid?, grid?}` | UI パネルの見え方（縦横比の番号・拡大・背景）。`drawn` は前のフレームに絵を描いたか |
| `ui.hover` | `{name}` か `{id}`、`{}` で外す | マウスの代わりの指をその UI の上に置く（再生中だけ。OS の入力を通さない）。押していた同じボタンの上で離すと押したことになる |
| `ui.press` | `{name}` か `{id}` | 指をその UI の上に置いて押したままにする（あとで同じ物に `ui.hover` で離す） |
| `ui.play` | `{name, motion, restart?, stop?}` | C# の `PlayUIMotion` と同じに動き（`resources/ui/motions/<motion>.uimotion.json`）を流す。`stop: true` でやめる |
| `ui.show` / `ui.hide` | `{name}` | C# の `ShowUI` / `HideUI` と同じ（hide は UIMotion の hide を流し終えてから消える） |
| `ui.motion` | `{name, motion, seconds}`、`{}` で終わる | その動きをその時刻で止めて見せる（タイムラインと同じ。見た目だけ） |
| `ui.focus` | `{name}`、`{}` で無くす | パッド・キーで選ぶボタンを決める（C# の `FocusUI`）。見えていて押せるボタンだけ |
| `ui.nav` | `{move?: up / down / left / right}` か `{submit: true}` | 十字キー・矢印と決定の代わり（OS を通さない）。何も選んでいなければ `selectFirst` の物を選ぶ |
| `uimotion.open` | `{motion, name?}` | UI パネルのタイムラインで動きを開く（無ければ新しい空の動き。保存するまでファイルはできない）。`name`（無ければ選んでいる物）が対象 |
| `uimotion.state` | `{}` | 開いている動き（名前・対象・時刻・録画・保存していないか・JSON） |
| `uimotion.set` | `{time?, record?, length?, loop?, hold?, gameTime?, curve?, track?, key?}` | 時刻（その時刻で止めて見せる）・録画（入れている間の `ui.drag` と Inspector の変更は、その時刻のキーになる）・長さなど・カーブの表示・選ぶトラックとキー |
| `uimotion.key` | `{track, key, seconds?, value?, ease?, delete?}` | キーの時刻・値（カーブで点を動かす・下の欄と同じ）・緩急を変える・消す |
| `uimotion.addkey` | `{track, seconds}` | カーブのダブルクリックと同じにキーを足す（値はその時刻のカーブの値。形は変わらない）。足したキーの番号（`key`） |
| `uimotion.save` / `uimotion.undo` / `uimotion.redo` / `uimotion.close` | `{}` | 保存（`resources/ui/motions/`）・タイムラインの元に戻す / やり直す・閉じる（保存していない変更は捨てる） |
| `ui.state` | `{name, state, preview?}` | C# の `SetUIState` と同じに状態を決める（`""` で Button の状態へ）。`preview: true` なら UI パネルの「状態」の欄と同じ（その物を選び、子と一緒にその状態で見せる。この間の `ui.drag` は UIStates のその状態へ入る。`"normal"` で終わる） |
| `ui.click` | `{name}` か `{id}` | ボタンを押したことにする（次の Behaviours で、押した物と親・祖先の `OnUIAction` が呼ばれる）。押せない・隠れているなら失敗 |
| `editor.layout` | `{save?, restore?}` | パネルの配置のテンプレ（エンジンの `resources/templates/editor_layout.ini`）に今の配置を書く・テンプレに戻す。省けば場所とあるかを返す（Debug） |
| `editor.panel` | `{name?, open?}` | パネルの一覧（名前・開いているか・閉じられるか）。`name` と `open` で開く・閉じる（Debug） |
| `palette.list` / `palette.run` / `palette.show` | `{query?}` / `{id}` / `{visible?, query?}` | コマンドパレットの命令の一覧（パレットと同じ絞り方と並び）・実行・開く（`docs/design/editor.md` の「コマンドパレット」） |
| `camera.state` | | ゲームのカメラ: 使っている物（`used`）・見せる姿勢（`position` / `forward` / `fov`）・ブレンドの進み・揺れの強さ・各カメラの優先度（ゾーンの後）と CameraFollow の yaw / pitch / 距離 / 壁（`docs/design/camera.md`） |
| `camera.shake` | `{strength, seconds}` | C# の `Camera.Shake` と同じ（本当の時間で消える） |
| `editor.view` / `editor.camera` | `{mode}` / `{position, yaw, pitch, fov}` | Game / Debug ビュー（Tab と同じ）・Debug ビューの自由なカメラ |
| `editor.pick` / `editor.tool` | `{x, y}`（0〜1） / `{tool, local}` | 画面の点で選ぶ（クリックと同じ。もう一度で奥へ）・ギズモの道具 |
| `editor.undo` / `editor.redo` / `editor.history` | | 元に戻す・やり直す（Ctrl+Z / Ctrl+Y と同じ）・手順の一覧。編集の命令（`entity.set` など）も履歴に残る |
| `play.start` / `play.stop` / `play.pause` / `play.step` / `play.keep` / `play.state` | `{seconds?}`（step）/ `{name?}`（keep） | エディタの再生・停止（停止で再生する前に戻る）・一時停止・コマ送り・Transform の持ち帰り・今の状態。再生中は `scene.save` がエラー（`docs/design/editor.md`） |
| `input.press` | `{action, seconds?, axis?, name?}` | 操作を秒だけ押す（いちばん近い更新の回数。省くと1回。`axis` なら2軸。`frames` はエラー） |
| `time.state` / `time.scale` / `time.hitstop` | `{value}`（scale）/ `{frames}`（hitstop） | ゲームの時間・スローの倍率・ヒットストップ（実際のフレーム）（`docs/design/time.md`） |
| `post.kick` / `post.state` | `{effect, strength, seconds, color?}` / なし | ポストエフェクトの上乗せ（C# の `PostEffects.Kick` と同じ。ゲームの時間で消える）・今の強さ（`docs/design/rendering.md`） |
| `render.stats` | | 前のフレームで描いた数（`drawn`）・視錐台の外で描かなかった数（`culled`。Game ビューだけ）・描いた三角形の数（`triangles`。布は数えない）・パイプラインの設定し直しの回数 |
| `effect.list` / `effect.play` | / `{effect, position?, rotation?}` | エフェクトの一覧・今すぐ出す（C# の `Effect.Play` と同じ。終わったら消えるエンティティ。`rotation` は度）（`docs/design/effects.md`） |
| `effect.stop` / `effect.state` | `{name}` / `{name, particles?: N}` | 新しく出すのをやめる・動いている様子（経過フレーム・生きている粒の数。N を渡すと粒の場所も） |
| `effecteditor.*` | | エフェクトエディタ（Debug だけ。開く・選ぶ・値を書く・足す・保存・元に戻す・時刻・プレビューの絵の書き出し）。一覧は `docs/design/effect_editor.md` |
| `animation.state` / `animation.preview` | `{name}` / `{name, seconds}` | アニメーションの今の状態（クリップ・時間・骨の名前。読むだけ）・止めている間の姿勢の時間（`docs/design/animation.md`） |
| `script.list` / `script.find` / `script.open` / `script.new` | / `{name}` / `{name}` / `{name}` | C# のファイルと読んでいる部品の一覧・部品からファイルを探す・`.cs` のアプリで開く・ひな形から作る（`docs/guide/05_scripts.md`） |
| `inputmap.list` / `inputmap.get` / `inputmap.set` | / `{file}` / `{file, action, value}` | 割り当ての表の一覧と書ける名前・ゲームが使っている表（ファイルと同じ形）・操作を1つ足す / 置き換える / 消す（`value: null`）してすぐ保存。知らない名前と `resources/input/` の外は断る（`docs/design/input_map_editor.md`） |
| `inputmap.editor` / `inputmap.editor.state` / `inputmap.capture` | `{visible?, file?}` / / `{action, binding?, part?, control?, cancel?}` | Input Map Editor（Debug）を出す・開く・今の様子（待っているか・ゲームへの入力を止めているか）・押して決めるのを待つ / `control` でそれを押したことにする / やめる |
| `audio.list` / `audio.play` / `audio.stop` | / `{sound, position?, volume?, pitch?}` / `{id?}` | 音の一覧・鳴らす・止める（`id` が無ければ全部）（`docs/design/audio.md`） |
| `audio.music` / `audio.group` / `audio.preview` | `{sound?, fadeSeconds?}` / `{name, volume?}` / `{sound}` | BGM の切り替え（`sound` が無ければ止める）・グループの音量・試聴 |
| `audio.state` | | 鳴っている音（音量 `gain`・左右 `pan`・高さ `pitch`）・BGM・グループ・音を出せるか（`device`） |
| `effect.stats` | | 前の描画で描いた数と、エンティティが消えた後に粒が寿命を終えるのを待っているエフェクトの数（`orphans`）・GPU で生きている粒の数（`gpuAlive`。少し遅れる） |
| `collision.hits` | `{name}` か `{id}` | Collider の最後の判定の当たり（相手・Enter/Stay/Exit・向き・深さ） |
| `debug.colliders` | `{on?}` | 当たり判定の形を全部、線で見せる・隠す（シーンに `ColliderGizmo` が要る。エディタで選んでいる物は、これが無くても出る）。`on` を省くと今の状態を返す |
| `physics.raycast` | `{origin, direction, maxDistance?, layers?, ignore?}` | 光線のいちばん近い当たり（`hit`・`entity`・`distance`・`point`・`normal`）。`layers` は `"Wall,Enemy"` |
| `physics.overlap` | `{center, radius, layers?, ignore?}` | 球に重なる物（`entities`・`count`） |
| `package.title` | `{game?, title?}` | タイトルバーの文字（game.json の `"title"`）を読む・書く（今のゲームならすぐ窓に映す） |
| `package.show` / `package.run` / `package.status` / `package.cancel` | `{visible?}` / `{game?, config?, build?, smoke?, project?, pdb?, layout?}` / `{lines?}` / | 配布物を作る窓（Debug だけ描く）・package.mjs を裏で走らせる（省いた値は窓の選び）・状態（`idle` / `running` / `succeeded` / `failed` / `canceled`・今の段・最後の行・コミットしていない変更の数）・やめる（子まで止める）。`docs/design/games.md` の「配る」 |
| `character.state` | `{name}` か `{id}` | CharacterBody の保存しない値（`grounded`・`velocity`・`groundNormal`）と、作り方の間違い `check`（`noCollider`・`notSolid`・`noSolidObstacle`・`footBelowOrigin`・`suggestedCenterY`。`docs/design/character.md`） |

## 起動の引数（`Framework/LaunchOptions.h`）
| 引数 | 中身 |
|---|---|
| `-smoke` | 起動テスト。決めたフレーム数だけ回して終わる。**終了コードは問題が 0 なら 0、あれば 1**。結果は `logs/smoke.json` |
| `-frames N` | 起動テストのフレーム数（既定 300） |
| `-screenshot P` | 起動テストの最後のフレームを PNG で P に書く |
| `-game N` | 開くゲーム（`Games/N/`）。無ければ前回のゲーム |
| `-scene P` | 最初に開くシーンの JSON を差し替える |
| `-pipe NAME` | 窓口のパイプ名（既定 `ewanengine`。2つ同時に動かすとき） |
| `-gpuvalidation` | D3D12 の GPU 側の検査を入れる（Debug だけ。とても重い。前はいつも入れていた） |
| `-warp` | ソフトウェアの GPU（WARP）で描く。GPU の無い CI 用（ハードウェアの GPU が無いときも自動で WARP）。速さのため画面は縦横半分（960x540） |
| `-test P` | 操作の流れの自動テスト（台本の JSON かフォルダ）。終了コードは全部通れば 0。結果は `logs/test.json`（`docs/design/tests.md`） |

## 「問題」
`ReportProblem(message)`（C# では `Debug.LogError`）で出す。ログに `[Problem]` が付き、数が数えられる。起動テストはこの数で合否を決める。
**直してほしい物だけ**を問題にする（シーンが読めない・部品やシステムが未登録・モデルが見つからない・GPU の失敗・C# の読み込み失敗や例外・入力の割り当ての誤り）。ただの報告は `Log`。

## 使い方の例
```bash
# 起動テスト（Games/Sandbox で。終了コードで合否）
../../generated/outputs/EwanEditor/Debug/EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png
# 動いているエンジンに命令
node project/tools/ewan/ewanctl.mjs input.press '{"action":"Jump","seconds":0.0167}'
node project/tools/ewan/ewanctl.mjs frame.wait '{"frames":10}'
node project/tools/ewan/ewanctl.mjs screenshot '{"path":"logs/jump.png"}'
```
MCP: リポジトリ直下の `.mcp.json` で `ewanengine` サーバーが登録されている（Claude Code で一度承認が要る）。道具は `ewan_call` と `ewan_screenshot`（画像で返る）。

## 気をつけること
- `screenshot` は GPU の完了を待つので、そのフレームは少し止まる。毎フレーム撮らない。
- 窓口は1つの相手とだけ話す（2つ目は1つ目が切れてから）。
- ImGui のパネルの操作（ボタンを押す）は窓口からはできない。要るなら命令として足す。
