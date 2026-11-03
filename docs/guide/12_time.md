# 12. 時間

（2026-11-03 時点）

## 決まった刻みで回る
ゲームの更新は **1 秒に 60 回の決まった刻み**で回る（描画が遅くても速くても同じ）。だから同じ入力なら同じ結果になり、自動テストが毎回同じに通る。

## 動く物は「毎秒の値 × DeltaTime」
```csharp
t.Position += velocity * Time.DeltaTime;   // velocity は m/秒
```
- `Time.DeltaTime` はこの更新で進んだゲームの秒。スロー・ヒットストップが効く。

## フレームで数える
格闘の発生・持続・硬直のように「何フレーム」で決めたい物は、`Time.FrameDelta`（この更新で進んだフレーム数）を足して数える。
```csharp
public float cooldownFrames = 8.0f;   // JSON のキーは単位を名前に書く（...Frames / ...Seconds）
float cooldown;
public override void Update()
{
    if (cooldown > 0.0f) { cooldown -= Time.FrameDelta; }
}
```
- 1 フレーム ＝ 1/60 秒のゲームの時間（`Time.FrameSeconds`、`Time.Frames(8)` で秒に直せる）。
- 猶予や寿命は秒、格闘のタイミングはフレーム、が目安。

## スローとヒットストップ
```csharp
Time.TimeScale = 0.5f;   // 半分の速さ（1 で元に戻す）
Time.HitStop(6);         // 実際のフレームで 6 フレーム、ゲームの時間を止める
```
- ヒットストップ中は DeltaTime が 0 になり、エフェクトも止まる。
- 人の手の速さで決まる物（入力の猶予）は `Time.UnscaledDeltaTime`（スローの影響を受けない）。

## くわしく
`docs/design/time.md`
