# キャラを歩かせる（CharacterBody）

（2026-11-08 時点）

プレイヤーや敵は `CharacterBody` 部品で動かす。重力・床・壁・坂・段差は部品が解くので、スクリプトは「この速さで動きたい」と頼むだけでよい。**Transform を直接書かない**（壁を抜ける）。

## シーンの作り方
Inspector の **+ 部品を足す** で付けると、要るシステムは `"systems"` に自動で入る。JSON を手で書くなら、`CharacterBody` は動かすものの後、`Transform` の前に置く。
```json
"systems": [ "PlayerInput", "InputCommand", "CommandMove", "Behaviours", "CharacterBody", "Transform", "Collision", "Camera", "Render" ]
```

| エンティティ | 部品 |
|---|---|
| キャラ | `Collider`（カプセル）・`CharacterBody`・`InputCommand`・`PlayerInput`・`CommandMove` |
| 床・壁 | `Collider`（`solid` は true、`movable` は false） |

```json
"Collider": { "shape": "capsule", "center": [0, 1, 0], "radius": 0.4, "height": 2, "layer": "Player", "hits": [ "Ground" ], "solid": true },
"CharacterBody": { "gravity": 30 }
```
- `hits` に床や壁の層を書く（床の側に自分の層を書いてもよい）。
- `center` の Y は高さの半分にする（足元が Transform の位置になる）。
- `CommandMove` は体があれば、それに速さを頼む。これだけで歩ける。

## C# から動かす
```csharp
if (Entity.Character is not CharacterBody body) { return; }

// ジャンプ・ノックバックは「残り続ける勢い」
if (Input("Jump").Pressed && body.IsGrounded)
{
    Vector3 v = body.Velocity;
    v.Y = 9.0f;
    body.SetVelocity(v);
}

// 踏み込みは「この更新だけの移動」。動かしたい間、Update で毎回呼ぶ
body.Move(Transform.Forward * 3.0f);
```
| 書き方 | 使いどころ |
|---|---|
| `body.Move(速さ)` | 歩き・踏み込み。呼ばなければ止まる |
| `body.SetVelocity(速さ)` | ジャンプ・ノックバック。重力と `drag` で勝手に変わる |
| `body.IsGrounded` | 前の更新の終わりに床に立っていたか |
| `body.GroundNormal` | 立っている床の向き |

速さは全部 m/秒。`DeltaTime` を掛けない（部品が掛ける）。スローとヒットストップはそのまま効く。

## 値（付録の `CharacterBody` にも）
| キー | 中身 |
|---|---|
| `gravity` | 重力（m/秒²）。0 で落ちない |
| `maxFallSpeed` | 落ちる速さの上限 |
| `drag` | 横の勢いが1秒に失う割合。大きいほどノックバックがすぐ止まる |
| `maxSlopeDegrees` | 立てる坂の角度。これより急なら壁 |
| `stepHeight` | 歩いて越えられる段差の高さ。カプセルのとき |
| `snapDistance` | 下り坂・下り段差で、この距離までなら床から離れない |

## AI で動かす
人の入力元（`PlayerInput`）を付けずに、スクリプトから同じ操作を入れる（[6. 入力](06_input.md)）。動かす側は人か AI かを知らない。
```csharp
Entity.SetInput("Move", new Vector2(0.0f, 1.0f));
```
見本は Sandbox の `scripts/InputWalker.cs`。

## 落ちる・抜けるとき
Inspector の CharacterBody の下に、作り方の間違いが橙の文字で出る。
| 出る文字 | 直し方 |
|---|---|
| 床・壁にならない（押し離すが切れている）: Ground | Ground の Collider の **押し離す** を入れる。立つ・止まるのは、押し離すが入った物だけ |
| 立てる床が無い | 当たる相手に床のレイヤーを足し、床の Collider の **押し離す** を入れる |
| 形の下の端が位置より 1.00 m 下 | Collider の **中心** の Y を、出ている値（カプセルなら高さの半分）にする。モデルが床に沈んで見えるのが直る |
| Collider が要る | Collider（形は capsule）を付ける |

## 気をつけること
- 立てるのは Collider の上だけ。モデルの三角形には立てないので、地形は箱を組み合わせて作る。
- 動く床に乗っても付いていかない。
- 親の付いたエンティティには使えない。

## 見本
Sandbox の `character` シーン（坂・段差・壁）と `action` シーン。台本は `resources/tests/character_body.json`。

## くわしく
`docs/design/character.md`
