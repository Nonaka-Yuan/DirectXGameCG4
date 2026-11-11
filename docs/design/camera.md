# カメラ（設計・2026-11-11。①a〜②b を作った）

プレイヤーを追う・スティックで回す・壁にめり込まない・揺れる・カメラを切り替えてなめらかにつなぐ、を **スクリプト無しで JSON に書ける**ようにする計画。
TomoEngine の `camera_director_system.md`（FollowCamera・Director・Volume）と見比べて、ユーザーと決めた。

## なぜ要るか
- 今の `Camera` 部品は映し方（視野角・近い面・遠い面・使う）だけ。場所は Transform で、動かすには親子で固く付けるか、C# で毎フレーム書くしかない。
- 親子だとプレイヤーと一緒に回ってしまい、遅れて付いてくることもできない。C# で書くと、`Behaviours` が `CharacterBody` より前に回るので、**プレイヤーが今回動く前の場所**を追って1刻み遅れる。
- 追う・回す・揺らす・切り替えるは、どのゲームでも要る。決まりの「データに名前で書けるか」に合うので、エンジンの部品にする。

## 決めたこと（2026-11-11）
| 決めたこと | 中身 | なぜ |
|---|---|---|
| カメラに付け、相手を名前で | Camera のエンティティに `CameraFollow` を付け、`"target": "Player"` と名前で追う相手を書く（Unity の Cinemachine と同じ） | カメラの値がカメラにまとまる。相手の入れ替えも名前1つ。親を名前で指す今の決まりとも合う。TomoEngine は「プレイヤーに付ける」が既定だが、カメラが2つあるときにどちらが使われるかが分かりにくい |
| 回す入力は相手の操作の名前 | 追う相手の `InputCommand` の `"Look"`（2軸）を読む。割り当て（右スティック・矢印など）は入力の JSON | 人も AI も窓口の `input.press` も同じ道を通る（台本で確かめられる）。マウスで回すのは、入力にマウスの動きを足してから（後で） |
| 最初の範囲 | 追従＋回す＋壁で寄る・揺れ（シェイク）・カメラの切り替え＋ブレンド | 三人称で最低限要る物と、演出（当たったときの揺れ・場所でのカメラの切り替え）。進む向きへの自動の回り込みは後 |
| 止めている間も追った位置を見せる | エディタで止めていても、相手の後ろの位置に置いて Game ビューで見せる（すぐに。なめらかにしない）。Inspector で距離を変えると、その場で見た目が変わる | 距離や高さを、再生せずに合わせられる。**保存してある Transform は書き換えない**（UI の状態と同じ考え。下の「守る形」） |

## 守る形（ここが設計の芯）
- **保存してある Transform は書き換えない。** 追従・揺れ・ブレンドの結果は `CameraComponent::runtime`（今もビュー行列を持っている所）の「見せる姿勢」にだけ書く。描画・視錐台・`CommandMove` の「カメラ基準」・C# の読み取りはこの姿勢を使う。
  - なぜ: Transform に書くと、再生中に保存できないのは同じでも、止めている間の追従（上の決めたこと）がシーンを書き換えて「保存していない」印が付く・元に戻すと取り合う。
- **計算するのは今の `Camera` システムの中**（新しいシステムを足さない）。`"systems"` では Camera は Transform と Collision の後なので、**プレイヤーが今回動いた後の場所**を追える（C# で書くより1刻み早い）。壁の判定は前の Collision の形を読む（`PhysicsQuery`）。
- 重ねる順は固定: 各カメラの「なりたい姿勢」（Transform か追従）→ どのカメラを使うか（優先度）と切り替えのブレンド → 揺れ（いちばん最後。どのカメラにも乗る）→ ビュー行列。
- 時間: 追従のなめらかさはゲームの時間（スローで遅くなる・ヒットストップで止まる＝相手も止まっている）。**揺れは本当の時間**（ヒットストップの間も揺れる。当たった瞬間の演出のため）。ブレンドは本当の時間（一時停止のメニューで切り替えても進む）。

## 部品
### `CameraFollow`（Camera のエンティティに付ける）
```json
"CameraFollow": {
  "target": "Player", "pivot": [0, 1.4, 0],
  "distance": 5, "minDistance": 0.6,
  "yawDegrees": 0, "pitchDegrees": 15, "pitchMinDegrees": -30, "pitchMaxDegrees": 70,
  "look": "Look", "yawSpeedDegrees": 180, "pitchSpeedDegrees": 120, "invertY": false,
  "followSeconds": 0.12,
  "avoidWalls": true, "wallLayers": ["ground", "wall"], "wallMargin": 0.25, "wallReturnSeconds": 0.3,
  "startBehind": true
}
```
| キー | 中身 |
|---|---|
| `target` / `pivot` | 追う相手の名前と、その中の見る点（相手のローカル。頭のあたり） |
| `distance` / `minDistance` | 見る点からの距離。壁で寄っても `minDistance` より近くはならない |
| `yawDegrees` / `pitchDegrees` | 回り込みの角度（水平・上下）。止めている間はこの値の向きで見せる。再生中は `look` で変わる（保存しない） |
| `pitchMinDegrees` / `pitchMaxDegrees` | 上下の範囲 |
| `look` / `yawSpeedDegrees` / `pitchSpeedDegrees` / `invertY` | 相手の `InputCommand` の操作の名前（2軸）と、倒し切ったときの1秒の角度。名前が空なら回さない |
| `followSeconds` | 見る点がどれだけ遅れて付いてくるか（時定数。0 でぴったり） |
| `avoidWalls` / `wallLayers` / `wallMargin` / `wallReturnSeconds` | 見る点からカメラへ光線を飛ばし、`wallLayers` の Collider に当たったら手前へ寄る（すぐ）。離れたら `wallReturnSeconds` で戻る（遠ざかるのはゆっくり。ガタつかないように）。レイヤーの選び方は Collider と同じ（シーンにある名前から） |
| `startBehind` | 再生を始めたとき、相手の向きの真後ろから始める（false なら `yawDegrees` のまま） |
- 相手が見つからなければ問題として報告し、Transform の位置のまま。
- `CommandMove` の「カメラ基準」は、見せる姿勢の水平の向きで前を決める（今は Transform を見ている）。

### `Camera` に足すキー（切り替え＋ブレンド）
| キー | 中身 |
|---|---|
| `priority` | 使うカメラは「`active` のうち `priority` がいちばん大きい物」（同じなら先に並んでいる物）。既定 0（今のシーンはそのまま） |
| `blendSeconds` / `blendEase` | **このカメラに切り替わるとき**、前の見せる姿勢からこのカメラへ移る秒と緩急（UI と同じ名前。既定 0 = すぐ切り替わる） |
- ブレンドは「切り替わった瞬間の見せる姿勢（写し）→ 新しいカメラの今の姿勢」へ寄せる（TomoEngine と同じ。相手が動いていても崩れない）。ブレンドの途中で別のカメラに切り替わったら、そのときの見せる姿勢から続ける。
- 場所・回転（球面の補間）・視野角を混ぜる。

### `CameraZone`（場所でカメラを切り替える。箱）
```json
"CameraZone": { "target": "Player", "camera": "SideCam", "priority": 10, "exitMargin": 0.5 }
```
- 自分の Transform（位置・回転・scale）の箱（±0.5 × scale）に `target` の位置が入っている間、`camera` の `priority` をこの値にする（出たら元に戻る）。出るときは `exitMargin` だけ広げて判定する（境目で行ったり来たりしない）。
- Collider の当たり判定は使わない（カメラの都合で当たり判定のレイヤーを増やさない。TomoEngine と同じ判断）。
- 箱は Debug ビューで線で見せる（選んだ物は濃く）。

### 揺れ（シェイク）
- C#: `Camera.Shake(strength, seconds)`（`strength` は 0〜1 の目安。足し合わせて 1 で止める）。使っているカメラに乗る。
- 揺らし方は、なめらかなノイズで場所と回転を少しずらす（`trauma` の2乗で強さを決める、よく使われる形）。強さの上限（m・度）はエンジンの既定、ゲームで変えたいときは `Camera` の `shakeMaxOffset` / `shakeMaxDegrees`。
- 本当の時間で減る（ヒットストップ中も揺れる）。窓口 `camera.shake`。

### C#
| API | 中身 |
|---|---|
| `Camera.Shake(strength, seconds)` | 上の揺れ |
| `entity.SetCameraPriority(n)` | カメラの優先度を変える（中身は SetComponentJson）。切り替えはブレンドで |
| `Camera.Position` / `Camera.Forward` | 使っているカメラの見せる姿勢（読むだけ。前の更新の値）。照準などに |
- 見せる姿勢は、前の更新で Camera システムが作った値（Behaviours は Camera より前に回る）。

### 窓口・台本
- `camera.state`: 使っているカメラの名前・見せる姿勢・ブレンドの進み・追従の yaw / pitch・壁で寄った距離・揺れの強さ。
- `camera.shake {strength, seconds}`。
- 台本: 相手を動かすと付いてくる（`followSeconds` 後に近づく）・`input.press` の `Look` で yaw が回る・pitch の範囲で止まる・壁の前で距離が縮む・優先度を上げると切り替わり、ブレンドの途中は間の場所・ゾーンに入ると切り替わる・揺れが本当の時間で消える。

## エディタ
- Inspector は JSON から自動（`wallLayers` はシーンにあるレイヤーの名前から選ぶ。Collider と同じ欄）。
- Debug ビューで、追従の線（見る点・なりたい位置・壁の光線と当たった所）と `CameraZone` の箱を線で見せる（ゲームのカメラの視錐台の線と同じ所で）。
- 止めている間も追従の姿勢で Game ビューに見せるので、`distance` などを動かすとすぐ見える。

## 段階
| 段階 | 中身 | 確かめ方 |
|---|---|---|
| ①a（済） | 見せる姿勢（runtime）・`CameraFollow`（追う・回す・上下の範囲・なめらか・壁で寄る・止めている間も見せる）・カメラ基準の移動が見せる姿勢を使う・入力の `Look`（Sandbox の割り当てに右スティックと矢印）・`camera.state` | 台本＋手触りはユーザー |
| ①b（済） | 揺れ（C# の `Camera.Shake`・窓口・本当の時間） | 台本（強さが秒で 0 へ・ヒットストップ中も減る） |
| ②a（済） | `priority` と切り替えのブレンド・C# の `SetCameraPriority`・`Camera.Position / Forward` | 台本（ブレンドの途中の場所） |
| ②b（済） | `CameraZone`・Debug ビューの線 | 台本（入る・出る・境目で揺れない）・絵 |

各段階で手引き（新しい章 `docs/guide/20_camera.md`）と、この文書を直す。

## 作った形（2026-11-11）
- `ECS/CameraRig.h/.cpp`: `CameraPose`（場所と右・上・前・視野角。ブレンドは場所と向きを混ぜて直交に戻す）・`CameraFollowComponent`・`CameraZoneComponent`・`CameraRig::EvaluateFollow` / `ZonePriorities` / `Used` / 揺れ。
- **使うカメラは CameraSystem が1つ決め、`runtime.used` を立てて、見せる姿勢（ブレンドと揺れの後）を `runtime.view` / `position` / `fovDegrees` に書く。** 読む側（Render・Debug ビューの視錐台・`CommandMove` のカメラ基準・エディタの「寄る」の点・C# の `Camera.Position`）は `CameraRig::Used` で取る。前は読む側がそれぞれ「最初の active」を探していた（優先度とブレンドを入れると、それぞれが違うカメラを見る）。音の聞き手は Render が描いたビューを使うので、そのまま付いてくる。
- 使われていないカメラの `runtime.view` は、そのカメラ自身のなりたい姿勢（Transform か追従）。
- 揺れは `CameraRig` の中の表（シーンを読み直すと消える）。足した強さを残りの秒の割合で減らし、合計の2乗で、周波数の違う sin を重ねたずれを掛ける。
- C# の境目に `NativeApi.CameraShake` / `GetCamera` を足した（表の末尾）。`SetCameraPriority` は SetComponentJson。
- 見本のシーン `camera`（Sandbox。追うカメラ・後ろの壁・横のカメラとゾーン）と台本 `camera_follow`。弾（`Shot.cs`）が当たると `Camera.Shake(0.25, 0.2)`。
- 気をつけること: 追従の yaw / pitch は保存しない（再生をやめると保存してある値に戻る）。止めている間、Transform のギズモは置いた場所に出る（見せる場所とは違う）。

## その後（今回は作らない）
- 進む向きへ自動で回り込む（TomoEngine の autoAssist）・進む先を見せる（lead）・着地の下向き。
- マウスで回す（入力にマウスの動きとカーソルを閉じ込める処理を足す）。
- 壁の手前の物を透かす・ロックオン・カットシーンのレール。
- 固定・横スクロールなどの型（今は Transform に置いたカメラ＋ゾーンで代わりになる）。

## TomoEngine と変えた所
| TomoEngine | EwanEngine | なぜ |
|---|---|---|
| プレイヤーに `FollowCamera` を付ける（既定は自分を追う） | カメラに `CameraFollow`、相手は名前 | カメラが複数のときに分かりやすい。名前で指す今の決まりと合う |
| Director が rig のスタックを持ち、Volume が Push / Pop | 各カメラの `priority` と `CameraZone` が優先度を上書き。勝った物へブレンド | ECS では「カメラ＝エンティティ」なので、rig をエンティティにすれば Hierarchy・プレハブ・窓口がそのまま使える |
| つまみは TuningStore（全体で共通） | 値は部品の JSON（カメラごと） | データは部品に置く決まり |
| 入力はカメラが直接読む | 相手の `InputCommand` の名前 | 人も AI も台本も同じ道 |
| 見せる姿勢の考え方（ブレンドは写し → ライブ）・Volume は物理を使わない箱の判定・揺れは最後に乗せる | 同じ | 使ってみて良かったと TomoEngine の文書にある物 |
