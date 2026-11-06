# アニメーション

（2026-11-06 時点）

## モデルを動かす
1. クリップ（Blender のアクションなど）が入った `.glb` を `resources/名前/名前.glb` に置く。
2. エンティティに **MeshRenderer**（モデル `名前`）と **Animation** を付ける。
3. Inspector の **クリップ** で選ぶ。再生しなくても、**姿勢を見る** の時間のスライダーで、シーンの中で姿勢を確かめられる。

見本は Sandbox の `robot` シーン（File → シーンを開く）。

## C# から流す
```csharp
Entity.PlayAnimation("Run");            // 前の姿勢から 0.2 秒で混ぜる
Entity.PlayAnimation("Idle", 0.5f);     // 0.5 秒で混ぜる
Entity.PlayAnimation("Attack", 0.05f, loop: false, restart: true); // 1回だけ。同じクリップでも頭から
```
同じクリップを続けて呼んでも頭には戻らない（中で JSON を作るので、変わったときだけ呼ぶと軽い）。

**長さや「終わったか」は読めない。** 技の長さは JSON の値（フレーム）で決めて、絵をそれに合わせる。クリップの長さを変えてもゲームが変わらないようにするため。

```csharp
public float attackFrames = 24.0f;      // 技の長さは自分の値で
float elapsed;

public override void Update()
{
    elapsed += Time.FrameDelta;
    if (elapsed >= attackFrames) { Entity.PlayAnimation("Idle"); }
}
```

## 上半身だけ別に流す
走りながら撃つときに。`chest` は骨の名前で、そこから先だけが替わる（骨の名前は Inspector の「上半身の起点」の一覧で見られる）。
```csharp
Entity.PlayUpperAnimation("Shoot", "chest");
Entity.StopUpperAnimation();
```

## 骨に物を付ける
武器や銃口に。付ける物のエンティティに次を設定する。
1. Transform の **親** をモデルのエンティティにする。位置などは骨からのずれ。
2. **BoneAttachment** を足して、**骨** に名前（`hand_r` など）を書く。

見た目だけ。当たり判定はここから取らず、別のエンティティで作る。

## 足音やエフェクトを出す（イベント）
モデルの隣に `名前.anim.json` を置く。
```json
{
  "clips": {
    "Run": {
      "events": [
        { "frame": 9, "sound": "footstep", "joint": "foot_l", "volume": 0.5 },
        { "frame": 27, "effect": "dust", "joint": "foot_r" }
      ]
    }
  }
}
```
`frame` はクリップの中の時刻（60 で 1 秒）。**音とエフェクトだけで、C# へは知らせない。** ダメージなどはアニメーションに頼らず、C# と JSON で決める。

## 時間
ゲームの時間で進む（スローで遅く、ヒットストップで止まる）。`Animation` の **速さ** で倍率を変えられる。

## 困ったとき
- 動かない: クリップの名前が合っているか（`[Problem]` の行）、`.glb` に骨とクリップが入っているか。
- 付けた物が動かない: 親がモデルのエンティティか、骨の名前が合っているか（`[Problem]` の行）。

## くわしく
`docs/design/animation.md`
