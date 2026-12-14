# 5. C# スクリプト

（2026-12-15 時点）

## 開く・作る
- **作って付ける**: Inspector の **+ 部品を足す → 新しいスクリプト...** で名前を打つと、ひな形の `名前.cs` ができて開く。ビルドが終わると、選んでいるエンティティに自動で付く。
- **作るだけ**: **File → 新しいスクリプト...**。
- **開く**: Inspector の C# の部品の見出しの **開く**、または Assets の **Script** をダブルクリック。開くのは Windows で `.cs` に関連付けられたアプリ（無ければ scripts フォルダが開く）。
- **付ける**: Assets の Script を Inspector へドラッグするか、**+ 部品を足す** から選ぶ。作ったばかりのスクリプトは、ビルドが終わると付けられる（Scripts パネルで見られる）。
- ファイルの名前とクラスの名前は揃える（Assets からのドラッグはファイルの名前で部品を探す）。

## 書く場所と入れ替え
- `Games/<名前>/scripts/*.cs`。.NET 10・名前空間はゲームの名前（Sandbox なら `Sandbox`）。
- ゲームを開くときにエンジンがビルドする（Visual Studio で C# をビルドしなくてよい）。
- **Debug でエンジンが動いている間に保存すると、裏でビルドして入れ替わる**（Scripts パネルに「入れ替えた」）。入れ替えでは public なフィールドの値は残り、それ以外は消える。
- ビルドに失敗したら、前のコードのまま動く（Scripts パネルに理由）。

## Behaviour（部品になるスクリプト）
```csharp
using System.Numerics;
using EwanEngine;

namespace Sandbox;

public sealed class Mover : Behaviour
{
    public float speed = 3.0f;        // public は保存され、インスペクタに出る
    [SerializeField] float limit = 5; // private でも [SerializeField] なら保存
    float elapsed;                    // それ以外は保存されない（入れ替え・読み直しで消える）

    public override void Start() { }  // 最初の Update の前に1回

    public override void Update()     // 1 秒に 60 回（固定の刻み）
    {
        Transform t = Transform;
        t.Position += t.Forward * (speed * Time.DeltaTime);
        Transform = t;                // 書き戻して初めて動く
    }
}
```
- クラスを書くだけで、**クラスの名前**で部品になる（シーンの JSON・インスペクタの「+ 部品を足す」）。別の名前にしたいときは `[ComponentName("名前")]`。
- 動くのは、シーンの `"systems"` に `"Behaviours"` があるとき（基本の形には入っている）。
- エディタで止めている間は Update が呼ばれない。

## よく使う物
| 書き方 | 中身 |
|---|---|
| `Transform`（`Position`・`Rotation`・`Scale`・`Forward`・`EulerRadians`） | 自分の位置。読んで、変えて、`Transform = t;` で書き戻す |
| `Rotations.AxisAngle(軸, ラジアン)`・`Rotations.Then(先, 後)`・`Rotations.FromEuler(v)` | 回転を作る・組み合わせる（System.Numerics の掛け算は順番の決まりが違うので、こちらを使う） |
| `Input("Jump")` | 操作（`.Down`・`.Pressed`・`.Released`・`.DoubleTap`・`.SingleTap`・`.Axis`）→ [6. 入力](06_input.md) |
| `Time.DeltaTime`・`Time.FrameDelta` | この更新で進んだ秒・フレーム → [12. 時間](12_time.md) |
| `Entity`・`Entity.Name`・`Entity.Has("Collider")` | 自分のエンティティ |
| `World.Instantiate("Shot", 位置, 回転)` | プレハブを出す（出せなければ null）→ [8. プレハブ](08_prefabs.md) |
| `Entity.Destroy()`・`other.Destroy()` | 消す（子もまとめて。更新の最後に消える） |
| `World.Query("ScoreBoard")` | その部品を持つエンティティを全部 |
| `Entity.GetComponent<Health>()`・`Entity.FindChild("Hitbox")` | ほかの部品・子を探す → 下の「ほかの部品と話す」 |
| `Physics.Raycast(...)`・`Physics.OverlapSphere(...)` | 光線と範囲で Collider を調べる → [7. 当たり判定](07_collision.md) |
| `Entity.Character` | 歩く物の体（`Move`・`SetVelocity`・`IsGrounded`）→ [キャラを歩かせる](19_character.md) |
| `Entity.SetInput("Move", 値)` | AI の入力 → [6. 入力](06_input.md) |
| `Entity.SetText("SCORE 1")` | 同じエンティティの Label の文字 |
| `Effect.Play("hit_spark", 位置)` | エフェクトを一発出す → [10. エフェクト](10_effects.md) |
| `PostEffects.Kick("radialBlur", 0.3f, 0.4f)`・`PostEffects.Flash(色, 強さ, 秒)` | 画面の効果を一瞬だけ上乗せ（必殺技・被弾）→ [11. 見た目](11_look.md) |
| `Scene.Load("stage2")`・`GameState` | シーンの切り替え・シーンをまたぐ値 → [4. シーン](04_scenes.md) |
| `Debug.Log("...")`・`Debug.LogError("...")` | ログ。直してほしいことは LogError（起動テストで数えられる） |

## 当たりを受ける
```csharp
public override void OnHitEnter(Hit hit)   // 触れた瞬間（OnHitStay: 触れている間、OnHitExit: 離れた）
{
    if (hit.Other.Has("Collectible")) { hit.Other.Destroy(); }
    Effect.Play("hit_spark", hit.Point);
}
```
- 呼ばれるのは、自分の Collider の「当たる相手」に相手のレイヤーを書いたときだけ → [7. 当たり判定](07_collision.md)。
- `hit.Other`（相手）・`hit.Normal`（自分を相手から離す向き）・`hit.Point`（だいたいの場所。見た目用）・`hit.Depth`。

## ほかの部品と話す
**C# の部品は、取ってそのまま呼ぶ。**
```csharp
if (hit.Other.GetComponent<Health>() is Health target)
{
    target.TakeHit(30.0f, 18.0f, Transform.Forward * 2.0f);
}
```
- 無ければ null。基底クラスやインターフェースでも取れる（`GetComponent<IDamageable>()`）。
- 別のエンティティを探すのは次の3つ。

| 書き方 | 中身 |
|---|---|
| `Entity.FindChild("Hitbox")` | 子・孫を名前で（無ければ null）。プレハブで `Hitbox#2` に付け直されていても `"Hitbox"` で見つかり、別の個体の子を取り違えない |
| `Entity.Parent` | 親（無ければ null） |
| `World.Find("Player")` | 全体から名前で最初の1つ（無ければ null） |

- 取った部品をフィールドに持ち続けるなら、使う前に `target.Entity.IsAlive` で相手が消えていないかを確かめる。
- 出した直後の相手は `Start` がまだのことがある。

**エンジンの部品（Collider など）は JSON で読み書きする**（専用の窓口がある物はそちらで: `Entity.Character`・`Entity.PlayAnimation`・`Entity.SetText`）。
```csharp
string? json = entity.GetComponentJson("Collider");
entity.SetComponentJson("Collider", "{\"enabled\":false}"); // 書いたキーだけ変わる
```
C# の部品にも使えるが、型を知っているなら `GetComponent` のほうが速く、打ち間違いがビルドで分かる。

## ScriptSystem（数が多い物をまとめて動かす）
```csharp
[SystemName("EnemyAI")]
public sealed class EnemyAI : ScriptSystem
{
    public override void Update(World world)
    {
        foreach (Entity e in world.Query("Enemy")) { ... }
    }
}
```
シーンの `"systems"` に名前で並べると回る。

## 決まり
- 動く物は「毎秒の値 × `Time.DeltaTime`」。フレームで数えたい物（攻撃の発生・硬直）は `Time.FrameDelta` を足して数える。
- 何を出すか（弾の種類など）は C# に書き込まず、プレハブやエフェクトの**名前**を public なフィールドで受け取る（中身は JSON 側）。
- 例外が出た Behaviour は止まり、`Debug.LogError` に出る。

## 例（Sandbox の `scripts/`）
`BoxHop`（跳ぶ・回る・着地のエフェクト）・`Shooter`（撃つ。`automatic` で押している間撃ち続ける）・`AimFacing`（狙う向きを向く。`turnDegreesPerSecond` で回る速さ・`cameraRelative: false` で AI の世界の向き）・`AimAtTarget`（決めた相手の方へ Aim を入れる AI）・`Dodge`（回避。出始めは無敵。`sound` は回避の長さだけ鳴らして止める（`stopSoundAtEnd`）。`Blocked` の間は出せず、`Cancel` で途中でやめる）・`DodgeRoll`（回避の間、見た目の子を親の中心のまわりに転がす。足元が原点のモデルは `restPosition`（ふだんの位置）と `boxCenter`（見た目の箱の中心）を書く）・`Enemy`（敵の体力。頭の上に体力のゲージを出し（`hpGauge`。満タンは `maxHp`、0 なら最初の `hp`）、減ったら減った量を浮かべる（`damageText`）。`destroyOnDeath` を false にすると、倒れても消えずに残る（ボス。倒れたかは `IsDead`）。倒れたら `deathSound` を鳴らす）・`EnemyRespawner`（消えた敵を出し直す）・`Boss`（ボス。右へ `speedPerSecond` で進み続け、追いつくとプレイヤーを押す。体力は同じエンティティの `Enemy`。倒れたら止まって `defeatClip` を1回流し、当たりを切る）・`Shot`（飛ぶ・当たる・点を足す。`bounces` で壁で跳ね返り、跳ねるごとに強くなる（`damage` 10 に、1回ごと `damageScalePerBounce` 1.5 倍。端数は四捨五入）。跳ねた瞬間に新しい強さを弾の右上に出す（`bounceText`）。跳ねると本体・光・尾・火花の色が替わる（`bounceTrail1〜3`・`bounceHitEffect1〜3`。尾は前の物に出すのをやめさせて、新しい物を子として出す）。`splitPrefab` を書くと、`SplitWall` の壁で跳ねたとき扇に分かれる。`PierceWall` の壁で跳ねると貫通になり、敵と盾（`Shield`）をすり抜ける。貫通の目印は子の `Spike`（`pierceMarkName`・`pierceMarkScale`））・`FallingWall`（影 → 落ちる → 着地で壁になる → 寿命で消える）・`SplitWall`（弾が分かれる壁の印と分け方。`perSide` 発ずつ左右へ `spreadDegrees` 度の扇。分けるのは `Shot` の側で、分かれた弾はもう分かれない。黄色い降ってくる壁のプレハブ `FallingSplitWall` に付けてある）・`PierceWall`（弾が貫通になる壁の印。赤い `FallingPierceWall`）・`Shield`（盾の印。壁と同じ層で弾を跳ね返すが、貫通の弾はすり抜ける。`ShieldEnemy` の盾）・`StageTimeline`（ステージの表（`resources/stages/<名前>.stage.json`）から壁と雑魚を出す・クリア。`walls` は決めた時刻にワールドの位置へ。`sets` は壁と雑魚のセット（`resources/stages/wall_sets.json` に名前で書いたプリセット。壁 `walls` と雑魚 `enemies` はセットの中の並び `dx`（見本の自機の位置が 0）と `z`・壁の寿命 `lifeSeconds`）を書いた順に時間で出す（i 番目は `setsStartSeconds` ＋ i × `setIntervalSeconds`。前のセットの壁が残っていても出す）。置く所はボスのかなり先で、いちばん左の壁の左端に、その壁が消えるときちょうどボスの頭（当たりの箱の右端）が届く所（ボスの `Boss.speedPerSecond` と壁の `FallingWall` の秒・大きさから毎回計算）。ボスが居ない・倒れたら残りのセットは出さずに表を終える。ランダムは使わない）・`Minion`（歩いてくる雑魚の決まり。ボスに触れたら消える・床から落ちたら消える。歩くのは AI の `ChaseX` → `CommandMove` → `CharacterBody` で、人の操作と同じ道。プレハブ `WalkingEnemy`・`WalkingShieldEnemy`）・`ChaseX`（決めた相手の x へだけ寄る AI。z は変えない。前からは `approachSpeed`（1.2 m/秒）、後ろに回ったら `chaseSpeed`（2.5 m/秒）で追い、x の差が `stopRange`（0.5 m）以内なら止まる。CommandMove は入力の大きさ × `speed` で動くので、欲しい速さ ÷ `CommandMove.speed` を Move に入れる。`CommandMove.speed` は速いほう以上にする）・`StageChunks`（床の区画のプレハブを、プレイヤーの前後に並べ続ける。`untilGone` の物（ボス）が居なくなったら前へ足すのをやめる。区画の根には印の `StageChunk`。プレハブに上と下の端の壁（子の `edgeTop`・`edgeBottom`）を両方置いておくと、区画ごとに片方だけ残す。どちらを残すかは区画の番号と `edgeSeed` から決まり、ばらばらに見えて毎回同じ並び）・`AimLine`（弾の予測線。狙う向きに、壁で跳ね返しながら `maxBounces` 回跳ねる所まで細い箱（プレハブ `AimLineSegment`）を並べる。跳ねるごとに弾と同じ色・敵の所で止まる。`maxBounces`・`width`・色は Inspector で）・`PopupText`（3D の点に出て、浮きながら薄くなって消える文字。`PopupText.Spawn` で出す）・`HpGauge`（体力のゲージ。相手の残りを子の塗り `HpGaugeFill` にすぐ出し、減った所は白い `HpGaugeDelay` が `delayHoldSeconds` 秒残ってから `delayShrinkPerSecond` で縮む。相手は `target` の名前、空なら UIRect の `worldFollow`（頭の上のゲージ。プレハブ `HpGauge`）。体力は `IHitPoints`（`Enemy` と `PlayerHealth`）で読む）・`PlayerHealth`（プレイヤーの体力。当たった後 `invincibleSeconds` 秒は無敵で、見た目の子（`modelName`）が点滅。0 で `gameOverLabel` の UI を出し、操作（PlayerInput・CommandMove）を止める。当たると `hurtSound`、0 で `downSound`）・`Fireball`（ボスの火球。前へ `speed` で飛び、プレイヤーに当たったら `damage` 減らして消える。壁と床でも消える。プレハブ `Fireball`）・`BossGun`（ボスが `intervalSeconds` ごとに、撃った瞬間の `target` の場所へ水平に `prefab` を撃つ。出す所は当たりの箱のいちばん前・高さ `height`。同じエンティティの `Enemy` が倒れたら撃たない）・`ContactDamage`（触れたプレイヤーの体力を `damage` 減らす。触れ続けると無敵が切れるたびに減る）・`Knockback`（吹き飛ばされる側。`Push` で頼まれた速さで決めた秒だけ動かされ、その間は歩けず回避も出せない。`passThrough` なら当たりを切って雑魚や火球をすり抜ける。壁と床は抜けない）・`BossBackGuard`（ボスの後ろへ回らせない。`target` がボスの真ん中（位置の x）より左へ行ったら、`knockbackSeconds` で頭（当たりの箱の右端）＋ `frontMargin` まで右へ飛ばす（相手の `Knockback` で。ダメージは無い）。ボスの真後ろ（箱の z の幅の中）なら、先に近いほうの横へ `sidestepSeconds` でよけさせてから。飛ばした後 `retrySeconds` は飛ばさない）・`BattleRule`（戦闘の決まり。`boss` の `Enemy` が倒れたら `clearLabel` を出して `clearDelaySeconds` 後に `clear`、`player` の `PlayerHealth` が 0 なら `deadDelaySeconds` 後に `dead` の出口を通る。その前に戦った秒・ボスに与えたダメージを GameState（`battleSeconds`・`bossDamage`・`bossMaxHp`）に書く）・`BattleResultView`（結果の見出しを outcome で CLEAR / GAME OVER にし、タイムとダメージを `timeLabel`・`damageLabel` に書く。BGM を `clearMusic` / `deadMusic` に替える）・`TwinBeam`（必殺技。自機の弾が敵に与えたダメージでゲージが溜まり（`chargeMax`。`Shot` が `TwinBeam.Charge` を呼ぶ）、満タンで `action` を押すと、溜め（`windupSeconds`。本当の時間で、世界は `windupTimeScale` のスロー・`specialCamera` の priority を上げてプレイヤーに寄る）→ 反対向きの2本のビームが `turns` 回転（1回転 `secondsPerTurn` 秒）。ビームは敵（`hitLayer`）を貫き、壁（`bounceLayer`）で跳ね返るたびに `damageScalePerBounce` 倍。同じ敵には `hitIntervalSeconds` に1回。見た目は伸ばした箱（プレハブ `BeamSegment`）を並べ、見た目の子（`modelName`）をビームの向きへ回して `clip` を流す。発動中も歩けるが、ふつうの弾（`Shooter`）は止まる。発動の音は `windupSound`、撃ち始めは `fireSound`、満タンになった瞬間は `readySound`。満タンのときだけ `readyLabel` の UI を出し、操作の説明の文字 `guideLabel` は溜まるまで `guideDimColor`・満タンで `guideColor`（黄色）にして UI の動き `guideMotion`（繰り返す物。既定 `ready_pulse`）を流し続ける。Shooter を止めるので、部品の並びは Shooter より前に置く）・`FollowLabel`（付いていく UI を、相手が居なくなったら消す）・`FollowX`（決めた相手の x にだけ付いていく。y・z・向きはそのまま。どこまで進んでも下に敷いてある大きな背景（海の水面・波紋のエフェクト）に付ける）・`ScoreBoard`（点数の表示）・`SceneDoor`（シーンの切り替え）・`TouchTint`（触れると色が変わる）

## くわしく
`project/EwanEngine/Scripting/CLAUDE.md`・C# の API そのものは `project/EwanEngine/Scripting/Managed/Api.cs` と `Behaviour.cs`
