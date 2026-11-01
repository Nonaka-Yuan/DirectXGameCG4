# ゲームの時間（固定の刻み＋deltaTime・秒とフレーム・スロー・ヒットストップ）

2026-11-01 に「60fps 基準の整数フレーム（dt を使わない）」から変えた。ユーザーと決めたこと:
- **固定の刻み＋dt**（Unity の FixedUpdate・UE の固定ステップと同じ形）。描画ごとの可変 dt にはしない。
- **時間は秒でもフレームでも書ける。** 速さは毎秒。格闘の発生・持続・硬直・ヒットストップはフレーム、入力の猶予・弾の寿命などは秒。
- スロー・ヒットストップを入れる。ヒットストップは**実際のフレーム**で数える（スロー中でも長さは同じ）。

## 形（`ECS/GameClock`。World ごとに1つ、`world.Clock()`）
| 値 | 中身 |
|---|---|
| `DeltaTime()` | この更新で進むゲームの時間（秒）。＝ 刻み × `timeScale`。ヒットストップ中・エディタで止めている間は 0 |
| `FrameDelta()` | この更新で進んだフレーム数（＝ DeltaTime × 60）。等速 1、スロー 0.5 で 0.5、ヒットストップ中 0 |
| `UnscaledDeltaTime()` | スロー・ヒットストップに左右されない秒（エディタで止めている間は 0） |
| `Time()` / `UnscaledTime()` | 始めてからの秒 |
| `SetTimeScale(s)` | 時間の速さ（負は 0） |
| `HitStop(frames)` | 実際のフレームでその間 0 にする（もう止まっていれば長いほう） |
- 1フレーム ＝ `GameClock::kFrameSeconds`（1/60 秒のゲームの時間）。**刻みの細かさとは別**（刻みを 120Hz にしても 1フレームは 1/60 秒）。
- 刻みは `kFixedDeltaTime`（`Base/FrameTimer.h`）。更新は刻みごとに1回で、回数は描画の速さに左右されない。だから**同じ入力なら同じ結果**（台本が毎回同じに通る）。
- スローは刻みの回数を減らさず、1回の DeltaTime を小さくする（回数を減らすと、補間の無い今の描画ではカクつく）。

## 書き方
- **C++ のシステム**: `world.Clock().DeltaTime()` を掛ける（例: `CommandMove` は `speed`（毎秒）× DeltaTime）。
- **C#**: `Time.DeltaTime` / `Time.FrameDelta` / `Time.UnscaledDeltaTime` / `Time.TimeScale` / `Time.HitStop(frames)` / `Time.Frames(n)`（フレーム → 秒）。
  ```csharp
  velocityY -= gravity * Time.DeltaTime;   // 毎秒毎秒
  frame += Time.FrameDelta;                 // 格闘の数え方: if (frame >= startupFrames) { 当たりを出す }
  ```
- **JSON**: 速さは毎秒、時間はキーの名前で単位を書く（`lifeSeconds`・`doubleTapSeconds`・`spinFrames`・`cooldownFrames`）。
- 人の手の速さで数える物（入力のダブルタップの猶予）は `UnscaledDeltaTime`（スローで猶予が伸びない）。
- アニメーション・雲は DeltaTime で進む（スロー・ヒットストップが効く）。

## 変えた物（前はフレーム）
| 物 | 前 | 今 |
|---|---|---|
| `CommandMove.speed` | 1フレームの距離 | 毎秒（×60） |
| 入力の `doubleTap` | フレーム数 | `doubleTapSeconds`（古いキーは `[Problem]`） |
| `Sky.cloudWind` | 1フレームの量 | 毎秒（×60） |
| 台本の `wait`・`maxFrames` | 更新の回数 | 秒（いちばん近い更新の回数に直す）・`maxSeconds`（古いキーは落とす） |
| 窓口の `input.press` / `play.step` | `frames` | `seconds`（`frames` はエラー） |
| Sandbox の C#（BoxHop・Shot） | 1フレームの値 | 毎秒（BoxHop の回転と Shooter の間隔はフレームのまま。格闘の数え方の例） |

## 窓口
`time.state`（今の時間・倍率・止まっているか）・`time.scale {value}`・`time.hitstop {frames}`。台本 `time_scale` で確かめる（スロー 0.5 で同じ入力の移動が半分・ヒットストップの間は動かない）。

## 変えていない物
- 窓口の `frame.wait {frames}` と起動テストの `-frames N` は**描画の回数**（ゲームの時間ではない）。
- エディタのコマ送りは更新の回数（`play.step {seconds?}` は秒を回数に直す）。
- 旧 API（Convoy・ThrustLimit）。もともと `kFixedDeltaTime` で秒を作っていた所はそのまま。

## 気をつけること
- 秒を引き算で数えると、端数で1回遅れることがある（0.2 − 1/60 × 12 がぴったり 0 にならない）。比べるときは少し許す（入力の猶予は 1e-5）。
- 描画の補間はまだ無い（高いリフレッシュレートのモニタでは、更新の無い描画で同じ絵が続く）。要るなら Transform の前の行列を持って描画で補間する。
