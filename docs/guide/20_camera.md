# カメラを動かす（CameraFollow・切り替え・揺れ）

（2026-11-11 時点）

プレイヤーを追う・スティックで回す・壁にめり込まない・場所でカメラを切り替える・揺らす、はスクリプト無しで JSON に書ける。見本は Sandbox の **Scene → camera**。

## 追うカメラ（CameraFollow）
Camera のエンティティに `CameraFollow` を足し、追う相手を名前で書く。
```json
{ "name": "Camera", "components": {
    "Transform": { "position": [0, 3, -9] },
    "Camera": { "fov": 50 },
    "CameraFollow": { "target": "Player", "pivot": [0, 2, 0], "distance": 8, "pitchDegrees": 15,
                      "look": "Look", "followSeconds": 0.12, "wallLayers": ["Ground"] } } }
```
| キー | 中身 |
|---|---|
| `target` / `pivot` | 追う相手の名前と、その中の見る点（相手の向きで。頭のあたり） |
| `distance` / `minDistance` | 見る点からの距離（m）。壁で寄っても `minDistance` より近くならない |
| `yawDegrees` / `pitchDegrees` | 水平・上下の角度。`startBehind` なら水平は相手の真後ろからのずれ。上下は正で見下ろす |
| `pitchMinDegrees` / `pitchMaxDegrees` | 上下に回せる範囲 |
| `look` / `yawSpeedDegrees` / `pitchSpeedDegrees` / `invertY` | 回す操作の名前（相手の InputCommand の2軸）と、倒し切ったときの1秒の角度 |
| `followSeconds` | 見る点が遅れて付いてくる時定数（0 でぴったり） |
| `avoidWalls` / `wallLayers` / `wallMargin` / `wallReturnSeconds` | 壁で寄る。光線が当たるレイヤー（空なら全部・相手自身は除く）・隙間・離れたら戻る秒 |
| `startBehind` | 再生を始めたとき、相手の真後ろから |

- **回す操作は入力の JSON に足す**（Sandbox の `resources/input/default.json` の `Look`: 右スティックと矢印キー）。相手に `InputCommand` が要る。AI や台本（`input.press`）でも同じに回る。
- 動きを決めるのは Camera システム（相手が動いた**後**に回るので遅れない）。`"systems"` は今までどおり Camera が Transform と Collision の後。
- **カメラの Transform は書き換えない。** 追った姿勢は見せるだけ。止めている間も追った位置で Game ビューに見せるので、距離などを Inspector で動かすと、その場で見た目が変わる（Transform のギズモは置いた場所に出る）。
- 「カメラ基準」の `CommandMove` は、追って回した向きで前を決める。
- Debug ビューで、見る点（黄）・カメラへの線・壁に当たった所（赤）が線で見える。

## カメラを切り替える（priority・CameraZone）
- 使うカメラは、`active` のうち `Camera` の **`priority` がいちばん大きい物**（同じなら先に並んでいる物）。
- 切り替わるとき、**新しいカメラの `blendSeconds` / `blendEase`** で、前の見え方からなめらかに移る（0 ならすぐ）。
- 場所で切り替えるのは `CameraZone`（箱）。自分の Transform の箱（大きさは scale）に `target` が入っている間、`camera` の priority を `priority` にする。出るときは `exitMargin` だけ離れてから（境目で行ったり来たりしない）。
```json
{ "name": "SideCam", "components": { "Transform": { "position": [18, 4, 0], "rotation": [15, -90, 0] },
                                     "Camera": { "fov": 50, "blendSeconds": 0.6 } } },
{ "name": "SideZone", "components": { "Transform": { "position": [12, 1.5, 0], "scale": [6, 3, 8] },
                                      "CameraZone": { "target": "Player", "camera": "SideCam", "priority": 10 } } }
```
- C# から: `entity.SetCameraPriority(20)`（イベントで見せたいカメラに切り替える）。

## 揺らす
```csharp
Camera.Shake(0.4f, 0.3f);   // 強さ 0〜1 の目安（足して 1 で止まる）、0.3 秒で消える
```
- 本当の時間で消える（ヒットストップの間も揺れる）。使っているカメラに乗る。大きさは `Camera` の `shakeMaxOffset`（m）・`shakeMaxDegrees`（度）。
- Sandbox の弾（`Shot.cs`）は、当たると少しだけ揺らす。

## 向きを読む（照準など）
`Camera.Position`・`Camera.Forward`・`Camera.FovDegrees`（使っているカメラの見せる姿勢。前の更新の値）。

## 確かめる
- 窓口: `camera.state`（使っているカメラ・見せる姿勢・ブレンドの進み・揺れ・各カメラの優先度と追従の yaw / pitch / 距離）、`camera.shake`。
- 台本の見本: `resources/tests/camera_follow.json`。

## まだ無いもの
進む向きへ自動で回り込む・マウスで回す・壁の手前の物を透かす・ロックオン（`docs/design/camera.md` の「その後」）。
