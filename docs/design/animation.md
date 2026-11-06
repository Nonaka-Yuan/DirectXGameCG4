# アニメーション（`Animation`・`BoneAttachment`・イベント）

glTF（.glb）のモデルに入っているクリップを流す仕組み。骨を動かして頂点を変える所（スキニング。`Model` と `Skinning.CS`）は前からあり、その上に切り替えと C# からの操作を足した。

## 決めたこと（2026-11-06 にユーザーと）
- **どのクリップを流すかは C# が名前で言う。** 行動の状態（発生・硬直）は JSON と C# が持っているので、Unity の Animator Controller のような状態の表を別に持つと、状態の管理が2か所に分かれるから。状態の表はまだ作らない。
- **作った物**: なめらかな切り替え・上半身だけ別に流す・骨に物を付ける。C# から骨を回す（照準）はまだ作らない。
- **イベントは見た目と音だけ。C# へは知らせない。** 「挙動の根拠は JSON の値で、アニメーションの長さを根拠にしない」を崩さないため。
- **エディタは Inspector で選び、止めたまま時間を動かして姿勢を見る。** 専用の窓は作らない。

## 形
```
C# の entity.PlayAnimation("Run", 0.2f)  ─→  Animation 部品の値（clip・fadeSeconds・upperClip…）
                                                ↓
RenderSystem::Update（描画の分身が Model を持っている）
   値を Model へ渡す → ゲームの時間（DeltaTime）で進める → 通り過ぎたイベントを出す → 骨に付けた物の行列を合わせる
                                                ↓
RenderSystem::Draw  骨の行列を GPU へ → Skinning.CS → 描く
```
- **見た目だけなので、進めるのは Render の Update。** C# に「長さ」「終わったか」「骨の場所」を読ませない。技の長さは JSON の値で決める。
- **時間はゲームの時間。** スローで遅く、ヒットストップで止まる。エディタで止めている間は進まない。

## 切り替えの混ぜ方
クリップを替えた瞬間の**姿勢を写して**、そこから新しいクリップへ `fadeSeconds` 秒で混ぜる（なめらかに）。

前のクリップを流し続けて2つを混ぜる普通のやり方より少し単純だが、**混ぜている途中でまた替えても姿勢が飛ばない**（技を連打してもよい）。短い切り替えでは見分けがつかない。流し続ける方が欲しくなったら、走りと歩きの速さに合わせて混ぜるようなとき（ブレンドツリー）に作る。

上半身も同じ。`upperRoot` の骨から先だけを、覚えた姿勢から上半身のクリップへ混ぜる。やめるときは、覚えた姿勢から全身のクリップの姿勢へ戻してから消す。

## 骨に物を付ける（`BoneAttachment`）
親（Transform の `parent`）を骨のあるモデルのエンティティにして、`joint` に骨の名前を書く。Transform の値は骨からのずれ。子のエンティティも一緒に動く。
- 行列を合わせるのは Render の Update（アニメーションを進めた後）。**Effects と Draw には今の場所が見えるが、Behaviours と Collision には前の更新の場所が見える。当たり判定の根拠にしない**（当たる物は別のエンティティで作る）。

## イベント（モデルの隣の `名前.anim.json`）
```json
{ "clips": { "Run": { "events": [
  { "frame": 9, "sound": "land", "joint": "foot_l", "volume": 0.5 },
  { "frame": 27, "effect": "land_ring", "joint": "foot_r" }
] } } }
```
- `frame` はクリップの中の時刻（60 で 1 秒）。`joint` を省くとエンティティの場所。ファイルが無ければイベントは無い。
- 知らないキーは問題として報告する。書き換えると 0.5 秒以内に読み直す。全身のクリップと上半身のクリップの両方で鳴る。

## 使い方
```csharp
Entity.PlayAnimation("Run");                        // 0.2 秒で混ぜる。同じクリップなら何もしない
Entity.PlayAnimation("Attack", 0.05f, loop: false, restart: true); // 同じクリップでも頭から
Entity.PlayUpperAnimation("Shoot", "chest");        // chest から先だけ
Entity.StopUpperAnimation();
```
中では JSON を作って `SetComponentJson` するので、毎回の更新で呼べるが、変わったときだけ呼ぶ方が軽い。

窓口: `animation.state {name}`（読むだけ）・`animation.preview {name, seconds}`。値は `entity.set`。

## 気をつけること
- クリップの名前を間違えると問題として1回報告して、前のクリップのまま動く。
- `clip` が空ならモデルの最初のクリップ。
- 止めている間の姿勢はクリップの `previewSeconds`（保存しない）。再生を始めると頭から流れる。
- 一時停止のときは今の姿勢のまま。
- ヒットストップで姿勢は止まり、混ぜている途中の時間も止まる。
- モデルの向き: glTF は +Z が前で、人形の右手は -X。エンジンで左手系に直すと +X になる。
- **サブメッシュが1つのモデルのファイルの色**を、前は無視していた（白で描いていた）のを、この作業で直した。
- 見本: `resources/Robot/Robot.glb`（箱を骨に付けただけ。`project/tools/gen/gen_robot.mjs` で計算で作った）・`scenes/robot`・`scripts/RobotDemo.cs`。台本 `animation`。

## まだ無いもの
- 状態の表（Animator Controller）、ブレンドツリー、C# から骨を回す（照準）、ルートモーション、アニメーションの専用の窓。
