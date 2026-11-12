# エフェクトエディタ

`.effect.json`（`docs/design/effects.md`）をマウスで作る窓（Debug だけ）。メニューバーの **Effect** から開く。
Unity の Particle System のインスペクタと Effekseer の木と時間軸を合わせた形。

## 決めたこと（2026-11-03 にユーザーと）
- **開き方**: メニューバーの Effect（New Effect... / Open / Recent / Save / Save As... / Revert）と、Assets パネルの Effect をダブルクリック。
- **プレビューは自分の描画先**（暗い背景＋床のグリッド。シーンに左右されない）。仕上げ（ブルーム・トーンマップ）はゲームと同じ。
- **ゲームのシーンへは保存したときだけ映す。** プレビューにはすぐ映る。保存すると EffectLibrary の読み直しで、シーンで動いている同じエフェクトが変わる（「ファイルが正」を崩さない）。
- **カーブはグラフで点をドラッグ**（Unity と同じ触り方）。色は横の帯（グラデーション）。

## 形
```
EffectEditor（DataDrivenGame が持つ。シーンを切り替えても編集中の物が消えない）
  doc_（ordered_json）── 欄で書き換える ──► EffectAsset::Parse ──► EffectInstance（プレビューの再生）
                                                                      │
  Update（固定の刻み）: 再生を進める                                    ▼
  Draw（ゲームの描画の途中）: EffectPreview::Render ── EffectDrawer（Effects システムと同じ描く役）
                              └ 自分の HDR の絵＋深さ → 床のグリッド → エフェクト → HdrPostProcess::ResolveTo → 画面の形式の絵
  DrawImGui: 窓（プレビュー・木・インスペクタ・時間軸）と小窓。ImGui::Image で上の絵を出す
```
| ファイル | 中身 |
|---|---|
| `ECS/Effects/EffectEditor.*` | ファイル・元に戻す・再生・プレビューの操作・木・時間軸・メニュー・小窓・窓口の命令 |
| `ECS/Effects/EffectEditorFields.cpp` | インスペクタ。値の4つの形の欄・カーブのグラフ・色の帯・時間の単位 |
| `ECS/Effects/EffectPreview.*` | プレビューの描画先と仕上げ（自分の HdrPostProcess を持つ） |
| `ECS/Effects/EffectDrawer.*` | 粒を描く役（Effects システムから分けた。プレビューと共有） |
| `shaders/EffectGrid.PS.hlsl` | 背景と床のグリッド（床に当たった所は深さも書く） |

## 窓
- **上の帯**: 名前（変更ありで `*`）・Save・Undo・Redo・Play / Pause・Restart・Loop・速さ・親の動かし方（still / circle / line。尾や follow を見る）・New Seed・Grid・背景の明るさ。2行目に今のフレーム・粒の数・問題。
- **プレビュー**（左上）: ドラッグで回る・中ボタンのドラッグで動かす・ホイールで近づく・ダブルクリックで戻す。
- **木**（左下）: `+ Node`（後ろに足す）・`+ Child`・Dup・Del・上下。右クリックのメニューも同じ。左の `o` / `-` でプレビューだけ隠す。`(effect settings)` でエフェクト全体（time・description）。
- **インスペクタ**（右）: Spawn / Shape / Life & Motion / Look / Renderer / Appearance。描き方で出す欄が変わる（ring なら半径、sprite なら align など）。
  - **灰色の名前は書いていない＝既定値**。触ると書く。`x` で消して既定値へ（ファイルを手で書いた形に近く保つ）。
  - 値の4つの形は名前の右の選び欄で変える（value / random / from -> to / curve）。変えても今の値を引き継ぐ。
  - カーブ: 点をドラッグ・ダブルクリックで足す・右クリックで消す。下の欄で選んだ点を数で。ベクトルは x / y / z を選んで動かす。
  - 色のカーブ: 帯の下の印をドラッグ・帯をダブルクリックで足す・印を右クリックで消す。帯の下の細い所は不透明度。
  - 時間の欄は frames / seconds を選べる（変えると値を 60 倍・60 分の 1 にしてキーも書き換える）。
  - texture・model の欄には Assets パネルから落とせる。
- **時間軸**（下）: ノードごとに「出している間（濃い）」と「最後の粒が消えるまで（薄い）」。終わり無く出すノードは inf。押す・ドラッグでその時刻へ飛ぶ（止まる）。子の帯は親の出始めからの目安。

## 決まり
- **開いていたか・開いていたエフェクト・最近開いた物は imgui.ini の `[EwanEffectEditor][State]` に覚える**（2026-11-12）。次に起動したときも、配布物にパネルの配置を入れたとき（手引き 21 章）も、同じエフェクトを開いた形で始まる。窓の場所とドックは ImGui が覚えるが、窓を出すかはこの窓が決めるので別に覚える（前は覚えておらず、配布物を開くと Effect Editor が出なかった）。係は EffectEditor を作るとき（最初の NewFrame より前）に足し、戻すのは最初の `DrawImGui`。
- **編集するのは JSON そのもの。** 構造体に読んでから書き戻すと、手で書いた形（キーの有無・並び・秒とフレーム）が崩れるため。書き換えるたびに `EffectAsset::Parse` で読み直し、問題（知らないキーなど）は上の帯に出す。
- **元に戻すは JSON の写しを積む。** ドラッグの間は積まず、離したときに1手（`CommitIfChanged`）。木の操作と窓口の命令はすぐ1手。
- **時刻へ飛ぶのは頭から1フレームずつ進め直す**（乱数は種から作るので、同じ種なら毎回同じ絵）。600 フレームまで。値を変えても今の時刻のまま作り直すので、値の違いだけが見える。
- 保存は `SceneSerializer::ToText`（数だけの配列は1行）。保存していない変更があれば、別のエフェクトを開く・新しく作る・窓を閉じる前に聞く（Save / Don't Save / Cancel）。
- **この窓に触っている間、Ctrl+S / Ctrl+Z / Ctrl+Y はエフェクトの方に効く**（`EffectEditor::HasFocus`。SceneMenu と SceneEditor が見る）。
- プレビューは `DataDrivenGame::Draw` でシーンを描いた後に描き、`BindOffscreen` でゲームの絵に戻す。
- 画面の言葉は日本語、JSON のキーと値（"sprite"・"add"）は英語。欄の名前にマウスを乗せると説明と JSON のキーが出る（`docs/design/editor.md` の「画面の言葉」）。Development・Release では作らない（空の関数だけ）。

## 窓口の命令（`effecteditor.*`。Debug だけ）
| 命令 | args | 中身 |
|---|---|---|
| `effecteditor.show` | `{visible?}` | 窓を出す・隠す |
| `effecteditor.open` / `effecteditor.new` | `{name, discard?}` | 開く・新しく作って開く（保存していない変更があればエラー。`discard` で捨てる） |
| `effecteditor.state` | | 開いている物・ノードの一覧（場所・名前・深さ・隠しているか）・選んでいる物・時刻・粒の数・問題・元に戻すの数・カメラ |
| `effecteditor.select` | `{node?}` | 名前か JSON の場所（`/nodes/0`）で選ぶ。無ければエフェクト全体 |
| `effecteditor.set` | `{node?, key, value}` | 欄と同じ書き換え。`key` は `size` や `renderer/type`。`value` が null なら消す |
| `effecteditor.add` / `effecteditor.remove` | `{child?}` / | ノードを足す（選んでいる物の後ろか子）・消す |
| `effecteditor.save` / `effecteditor.undo` / `effecteditor.redo` | | |
| `effecteditor.time` / `effecteditor.play` | `{frames}` / `{on?, restart?, loop?, motion?}` | 時刻へ飛ぶ（止まる）・再生 |
| `effecteditor.camera` | `{yaw?, pitch?, distance?, target?, background?, grid?, inspectorScroll?}` | プレビューのカメラと背景。`inspectorScroll` はインスペクタの縦の位置（下の欄を撮るため） |
| `effecteditor.hide` | `{node, hidden}` | プレビューだけで隠す |
| `effecteditor.capture` | `{path}` | プレビューの絵（仕上げの後）を PNG に。フレームの絵ができた後で書く |
- 台本は `resources/tests/editor/effect_editor.json`（Debug で `EwanEditor.exe -game Sandbox -test resources/tests/editor`。CI の Development には命令が無いので、`resources/tests` の直下に置かない）。

## 気をつけること
- **描画パイプラインは a（不透明度）を書かない**（`GraphicsPipeline` の書き込みマスクが RGB）。自分の描画先を ImGui に出すときは、先に不透明で消しておく（消さないと a = 0 のままで透けて見えない。2026-11-03 にこれで何も映らなかった）。消す色は作ったときの ClearValue と同じに（違うと DX12 の警告で止まる）。
- GPU を待って絵を読む物（`effecteditor.capture`）は描画の途中で呼ばない。待つとコマンドリストが開き直され、その後の描画の設定（ディスクリプタヒープなど）が消えて落ちる。`EngineCommands::RunAfterFinalImage` で、フレームの絵ができた後に。

## GPU の粒
ノードの「GPU で動かす」で計算を gpu にすると、`forces` の欄が出る。プレビューも同じ仕組みで動く（プレビュー用のプールを別に持つ）。時間軸で飛ぶと、消して頭から計算し直す（`effecteditor.state` の `gpuAlive` が今の数）。

## まだ無いもの
- 子を持たない Sprite の GPU の粒（`docs/design/effects.md` の作る順）
- プレビューに今のシーンの空や物を出す・プレビューの中でエフェクトを動かす道具（今は still / circle / line だけ）
- カーブの点の傾き（今は直線でつなぐだけ）
- 複数のエフェクトを同時に開く（タブ）
