# 操作の流れの自動テスト（台本）

「押す → 待つ → 確かめる」を JSON の台本に書き、エンジンの中で流して合否を出す。
挙動を変えたときに、前にできていたこと（動く・跳ぶ・撃つと当たる・壁で止まる…）が壊れていないかを毎回同じ手順で確かめる。
起動テスト（`-smoke`）が「起動して問題が出ない」を見るのに対し、こちらは「操作したら決めたとおりに動く」を見る。

## 流し方
```bash
# ゲームのフォルダ（Games/Sandbox）で。台本1つでも、フォルダ（中の *.json を名前順に全部）でもよい
EwanEditor.exe -game Sandbox -test resources/tests
```
- 終了コードは全部通れば 0、1つでも落ちれば 1。結果は `logs/test.json`（台本ごとの passed・frames・failures）とログの `[Test]` の行。
- **Debug / Development だけ**（命令の登録表は窓口と同じ物で、Release には入っていない）。
- ウィンドウのまま（フルスクリーンにしない）。

## 台本の形（`resources/tests/*.json`）
```json
{
  "description": "Fire で撃つとコインに当たり、両方消えて点数が増える",
  "steps": [
    { "do": "entity.set", "args": { "name": "Box", "component": "Transform", "value": { "position": [0, 0.5, 0] } } },
    { "wait": 0.0333 },
    { "do": "input.press", "args": { "action": "Fire", "seconds": 0.0167 } },
    { "wait": 0.2 },
    { "expect": "entity.get", "args": { "name": "Coin" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "ScoreLabel" }, "at": "components.Label.text", "equals": "SCORE 1" },
    { "screenshot": "logs/tests/shoot_coin.png" }
  ]
}
```
| 手順 | 中身 |
|---|---|
| `{"do": 命令, "args"}` | 窓口の命令を呼ぶ（`docs/design/remote_console.md` の一覧のどれでも）。失敗したら落ちる |
| `{"wait": 秒}` | その秒（いちばん近い更新の回数。最低1回）のあとに次へ |
| `{"expect": 命令, "args", "at", 比べ方}` | 命令の答えの `at` の場所の値を比べる |
| `{"screenshot": パス}` | ゲームの最終の絵を撮る（落ちたときに見る用） |
| `{"log": 文字}` | ログに出すだけ（どこまで進んだかの目印） |

- `at`: 点でつないだ場所。配列は番号（`"components.Label.text"`、`"worldPosition.1"`、`"hits.0.other"`）。省けば答え全体。
- 比べ方: `equals`（数は ±1e-4 まで同じとみなす）／`near` と `tolerance`（既定 ±0.01。配列なら要素ごと）／`greater`／`less`／`contains`（文字の一部・配列の要素）。
  比べ方を書かなければ、命令が通ったことだけを確かめる。
- `"error": true` か `"error": "文字"`: 命令が**失敗する**ことを確かめる（消えたものを `entity.get` すると "not found"）。
- 台本ごとの設定: `"scene"`（そのシーンを開いてから始める。無ければ起動シーン（`game.json` の `startScene`）から始める。`-scene` で渡したならそのシーン）・`"maxSeconds"`（既定 60。超えたら打ち切って落とす。古い `"maxFrames"` は落とす）・`"allowProblems"`。

## 決まり
- **テストの間は、1回の描画に更新をちょうど1回**にする（`Application` が FrameTimer の答えを使わない）。`wait` が機械の速さによらず決まった回数の更新になり、同じ台本はいつも同じ結果になる。
- 台本は**フレームの頭**（窓口の命令と同じ所。ゲームの更新の前）で進める。待つ手順か、あとで答える命令（screenshot）に当たるまで、そのフレームで続けて進む。
- 台本ごとに**シーンを読み直してから**始める（前の台本の変更を持ち越さない）。読み直したあと1回だけ更新を回してから手順に入る（Transform が一度も回っていないとワールドの位置が無いため）。
- 台本の間に「問題」（`ReportProblem`）が出たら、それも落ちた理由にする（`"allowProblems": true` で見逃す）。
- 命令はパイプを通さず、その場で呼ぶ（`RemoteConsole::Invoke` / `TakeLocal`）。外から窓口で確かめるより、1フレームだけの出来事（当たりなど）を取りこぼさない。

## 書くときのこつ
- 動かす前に、確かめたい物の位置・向きを `entity.set` で決めておく（シーンの初期値に頼らない）。
- 「何秒後か」を正確に決めたいときは、答えの値の変わり方（毎秒の速さ × 秒）から計算して `near` で。おおよそでよいなら `greater` / `less`。
- 1フレームだけの当たりは `collision.hits` では取りこぼすことがある（次の判定で Exit になる）。続いて当たっている物（壁など）か、結果（消えた・点が増えた）で確かめる。
- 落ちたときの手がかりに、`log` と `screenshot` を挟んでおく。

## Sandbox の台本（2026-10-30）
| 台本 | 確かめること |
|---|---|
| `move_and_jump` | Move で右へ動く・Jump で 2 より高く跳ぶ・着地すると 0.5 に戻る |
| `shoot_coin` | Fire で Shot（子の Glow 付き）が出る・コインに当たると Coin・Shot・Glow が消え、点数が 1・表示が "SCORE 1" |
| `wall_blocks` | 回った壁に正面から押し込むと、面から 0.75 の位置で止まり、Wall に当たり続ける |
| `reparent_keeps_position` | 親を変えても位置はそのまま・親を動かすと付いてくる・輪になる親は断られる・改名で子の parent も変わる |
| `editor_undo` | 値の変更・名前（子の parent も）・子ごと消す・プレハブを出す、を戻す・やり直す。消して戻した物に、その前の手順も戻せる |
| `editor_pick` | Debug ビューの自由なカメラで、画面の真ん中を選ぶと Crate・もう一度で奥の Ground・空で外す・ゲームのカメラは動かない |
| `scene_switch` | 扉に触れると C# の `Scene.Load` で room2 へ（暗転・再生のまま・GameState が残る）・再生中に main を開いても再生が続く・停止で再生を始めたシーンと再生前の GameState へ・変更の印（dirty）・無い名前は失敗 |
| `effects` | 粒が毎秒の速さで動く・ヒットストップで止まる・寿命で消えると `Effect.Play` のエンティティも消える・火花が出て消える・シーンのたき火が出続ける・知らない名前は失敗 |
| `action_combo` | 3段攻撃: 発生前は当たらない・当たると減る・窓の中で押すと次へ・押さなければ動けるようになる（`docs/guide/18_action.md`） |
| `character_body` | `character` シーンで: 落ちて立つ・AI の `SetInput` で歩いて壁で止まる・跳ぶ・坂を上る / 止まってもずれない / 下りても離れない・急な坂と高い段差は越えない・低い段差は越える・光線と範囲の問い合わせ・プレハブの子を `FindChild` で取り違えない・`GetComponent` で直接呼ぶ |
| `asset_import` | 拡張子で振り分ける・`.gltf` の `.bin` と絵も写す・知らない種類は断る・同じ名前は飛ばす / 別の名前（`_2` `_3`…）/ 上書き・`root` は `logs/` の下だけ（素材は `test_assets/import/`） |
| `collider_editor` | エディタで付けた Collider の初めの値（箱は押し離す・動かない、CharacterBody があれば足元に合うカプセル）・一時停止の間も形が Transform に付いてくる（光線で確かめる）・CharacterBody の作り方の間違い（足元のずれ・押し離すが切れた床）を `character.state` の `check` で知らせ、実際に落ちる |
| `auto_systems` | 部品を足すとシステムが標準の順番の位置に入る・元に戻すと外れる・やり直すと戻る・ファイルにあったシステムは部品が無くなっても外れない |
| `animation` | 人形のシーンで: C# から名前で流す・混ぜて切り替える・イベントでエフェクトが出る・上半身だけ別に流す・骨に付けた剣が付いて動く |
| `script_files` | C# のファイルの一覧・部品からファイルを探す・新しいスクリプトの名前の確認（作るのは試さない。ファイルが増えるので） |
| `audio` | シーンの BGM とたき火・C# の音（跳ぶ・着地）・消すと繰り返しが止まる・左右と距離・長さで終わる・同時に鳴らす数・グループ・ゲームの時間に従う音・BGM のつなぎ |
| `effect_gpu` | GPU の粒: 数が合う・ヒットストップの間は消えない・寿命で全部消えてエンティティも消える。絵を1枚撮る |
| `effect_shapes` | 輪とパラパラ漫画と土ぼこりの数・モデルの球と輪が出てエンティティに付いて動く・弾の尾の帯・弾が消えても尾は寿命まで残る（`effect.stats` の orphans）・寿命で消える。絵を3枚撮る |
わざと Shot の `hits` から Coin を外すと、`shoot_coin` だけが「Coin が消えていない・点数が 0」で落ち、ほかは通ることを確かめた。

- エディタの台本は `resources/tests/editor/`（`effect_editor`）。エディタの命令は Debug にしか無いので、CI（Development）が流す `resources/tests` の直下には置かない（フォルダは中のフォルダまでは見ない）。Debug で `EwanEditor.exe -game Sandbox -test resources/tests/editor`。

## CI で流す
- `.github/workflows/DevelopmentBuild.yml` が、ビルドの後に `-warp -smoke` と `-warp -test resources/tests` を流す。落ちたらジョブが落ちる。`logs/`（smoke.json・test.json・絵・ログ）は成果物 `sandbox-logs` として残る。
- **CI の機械には GPU が無いので、ソフトウェアの GPU（WARP）で描く**（起動の引数 `-warp`。ハードウェアの GPU が見つからないときも自動で WARP）。遅いが描く結果は同じ（この PC で、起動テスト 11 秒・台本4本 16 秒、絵も同じ）。
- **`-warp` のときは画面を縦横半分（960x540）で描く。** WARP は描く画素の数でほぼ時間が決まり、HDR・PBR・レイトレの影が入ってから 1920x1080 では1フレーム約 1.2 秒かかって、台本10本（約500フレーム）が CI の 10 分に収まらなくなった（2026-11-01）。
  半分にすると、この PC で起動テスト 41 秒・台本10本 172 秒。UI は画面の高さで伸縮し、クリックで選ぶのも 0〜1 の位置なので、台本の結果は変わらない。
- **CI の機械の WARP は、この PC の約6倍遅い**（起動テスト約4分。台本10本は約17分の見込み）。CI の打ち切りは起動テスト 10 分・台本 30 分にした（2026-11-01）。
  CI のログに起動テストと台本の秒数を出すので、台本を足したら30分に近づいていないかを見る。打ち切ったときは、どの台本まで進んだかを `[Test]` の行で出す。
  近づいてきたら、テストのときに1回の描画で更新を何回か回す（描く回数を減らす）ことを考える。
- **Development で流す**: 命令の登録表（台本が使う）が入っていて、Debug のように DX12 の警告で止まる（デバッガの無い所で落ちる）設定が無いから。
- いつ動くか: master への push・master への PR・手動（Actions のタブ）。作業用のブランチは PR を開くと動く。

## まだ無いもの
- 台本の中の繰り返し・変数・条件。要るようになったら C# で台本を書けるようにする。
- 落ちた手順の前後の絵を自動で撮る。
