# 全方位シューティングのプレイヤー ① 移動（と入力の割り当て）

場所: `Games/Sandbox` のシーン `AL4_2_battle`（ひな形の `player`）。
この回は **C++ も C# も書かない**。割り当ての表は Input Map Editor で作り、シーンの JSON を2か所直すだけ。

（2026-11-21 更新: 割り当ては Input Map Editor で直せるようになった（`docs/design/input_map_editor.md`）ので、手順 1 をエディタでの作り方に変えた。手で JSON を書くやり方も残してある）

## プレイヤーの作り方の全体（4回に分ける）
| 回 | 中身 | 書く物 |
|---|---|---|
| **① 移動（今回）** | 割り当ての表・斜めに見下ろして追うカメラ・左スティック／WASD で動く | JSON だけ |
| ② エイム | 右スティック／マウスで狙う向き。最後に触った方が勝つ。離したら最後の向きのまま | エンジン（C++）にマウスの割り当て `Mouse.Aim` を足す（Input Map Editor の一覧にも出す）＋C# で向く |
| ③ 射撃 | RT／J を押している間、間隔をあけて撃ち続ける | C#（`Shooter` を長押し対応に） |
| ④ 回避 | LT／Space で、入れた向きへ素早く動く | C#（`CharacterBody` に速さを渡す） |

## 何を・なぜ（設計の要点）
- **操作は名前で読む。** キーやパッドの割り当ては `resources/input/*.json` に書き、スクリプトは `Move` / `Aim` / `Fire` / `Dodge` という名前だけを読む。AI も同じ名前に値を入れるので、あとで敵の AI がこの4つを使っても動かす側は変えずに済む。
- **このゲーム用の割り当てを別のファイルにする。** Sandbox の `default.json` では Space が `Jump` に割り当てられているので、Space で回避するこのゲームとぶつかる。ファイルを分ければ、ほかのシーンを壊さない。
- **移動は今ある部品だけでできる。** `CommandMove`（2軸の入力→速さ）と `CharacterBody`（壁で止まる・重力）はもう `player` に付いている。`cameraRelative: true` なので「スティックの上＝画面の奥」になる。
- **カメラは `CameraFollow` で追う。** 回す操作（`look`）は空にする。全方位シューティングでは、カメラが回ると狙う向きの感覚がずれるため。`startBehind: false` にすると、プレイヤーの向きに関係なく、いつも同じ方角から見下ろす。

---

## 手順 1. 割り当ての表を作る（Input Map Editor）
できあがりは `Games/Sandbox/resources/input/shooter.json` に、次の4つの操作が並んだ表。

| 操作 | type | 割り当て |
|---|---|---|
| `Move` | axis2 | W/S/A/D（上下左右の4つ）・`Pad.LeftStick` |
| `Aim` | axis2 | `Pad.RightStick`（マウスは ② で足す） |
| `Fire` | button | `Key.J`・`Pad.RT` |
| `Dodge` | button | `Key.Space`・`Pad.LT` |

### エディタで作る（おすすめ）
エディタは**変えるとすぐ保存する**（元に戻すは無い。戻すなら git で）。

1. Debug でエディタを開き、メニューの **Game → Input Map Editor**。
2. 上のファイルの欄で `resources/input/default.json` を選んだまま、**「新しいファイル...」** → 名前に `shooter` → **「作って開く」**。
   今のファイル（default.json）の写しができ、`Move` / `Jump` / `Fire` / `Look` が入った状態で開く。ここから直していく（default.json は変わらない）。
3. **`Move`**: 十字キーの上下左右の割り当ての札の **x** で消す（WASD と左スティックだけ残す）。`doubleTapSeconds` は 0 にする（ダブルタップを使わないため）。
4. **`Jump` → `Dodge`**: 「名前」の欄を `Dodge` にして Enter。`Pad.A` の札を **x** で消し、**「+ キー / ボタン」** を押してからパッドの **LT** を握る。`doubleTapSeconds` は 0 に。
5. **`Fire`**: `Pad.X` を **x** で消し、「+ キー / ボタン」→ **RT** を握る。
6. **`Look` → `Aim`**: 名前を `Aim` に変え、矢印キーの上下左右の割り当てを **x** で消す（右スティックだけ残す）。
7. 左の一覧が `Move` / `Dodge` / `Fire` / `Aim` になり、札が橙（同じキーが2つの操作に入っている）になっていないことを見る。

- パッドが手元に無いときは、札を**右クリック**して一覧から `Pad.LT` / `Pad.RT` を選ぶ。
- 待っている間と、決めたキーを離すまではゲームに入力は届かない（Space を決めても、ほかの物は跳ばない）。
- 押して決めるとき、トリガーは「半分より握り込んだら押している」と読まれる（`ECS/Input/InputMap.cpp` の `ReadControlDown`）。軽く触るだけでは決まらない。
- 名前を変えても、ほかのファイル（C# の `Input("Jump")` など）は書き換わらない。今回の `shooter.json` はまだどこからも使っていないので、気にしなくてよい。
- 操作の並び（Move・Dodge・Fire・Aim）はファイルのまま残るだけで、動きには関係ない。

### 手で JSON を書く場合
エディタを使わないなら、**新しいファイル** `Games/Sandbox/resources/input/shooter.json` にこう書く（保存すると約0.5秒で読み直される）:

```json
{
  "actions": {
    "Move": {
      "type": "axis2",
      "bindings": [
        { "up": "Key.W", "down": "Key.S", "left": "Key.A", "right": "Key.D" },
        "Pad.LeftStick"
      ]
    },
    "Aim": {
      "type": "axis2",
      "bindings": [ "Pad.RightStick" ]
    },
    "Fire": {
      "type": "button",
      "bindings": [ "Key.J", "Pad.RT" ]
    },
    "Dodge": {
      "type": "button",
      "bindings": [ "Key.Space", "Pad.LT" ]
    }
  }
}
```
- `Pad.RT` / `Pad.LT` はアナログのトリガーだが、`button` に書くと「半分より押し込んだら押している」になる。
- `doubleTapSeconds` は書かない（ダブルタップで何かする予定が無いため）。

### どちらで作っても
- `Aim` のマウス（`Mouse.Aim`）は ② でエンジンに足してから加える。今はまだ書けない（ファイルに書くと「知らない名前」として問題が出て、その割り当ては飛ばされる）。
- できた表は窓口で確かめられる: `node project/tools/ewan/ewanctl.mjs inputmap.get "{\"file\": \"resources/input/shooter.json\"}"`。

## 手順 2. player の入力をこの表に替える
`Games/Sandbox/resources/scenes/AL4_2_battle.json` の `player` の `InputCommand` を書き換える。

置き換え前:
```json
        "InputCommand": {
          "map": "resources/input/default.json"
        },
```
置き換え後:
```json
        "InputCommand": {
          "map": "resources/input/shooter.json"
        },
```
- エディタなら Inspector の InputCommand の `map` の欄で替えてもよい（シーンの保存は Ctrl+S。割り当ての表と違ってすぐには保存されない）。
- `CommandMove` の `faceMove` は **今回は true のまま**にする。② で狙う向きを向くようにするときに false にする（今 false にすると、③ まで撃つ向きが変えられなくなるため）。
- `Shooter` の `fireAction` は `"Fire"` のままでよい（新しい表にも `Fire` がある）。今は押した瞬間に1発ずつ撃つ。長押しで撃ち続けるのは ③ で作る。

## 手順 3. カメラを追うカメラにする
同じファイルの `Camera` のエンティティに `CameraFollow` を足す。

置き換え前:
```json
    {
      "name": "Camera",
      "components": {
        "Camera": {
          "active": true,
          "far": 1000.0,
          "fov": 60.6,
          "near": 0.1
        },
        "Transform": {
          "position": [ 0.0, 8.05, -11.4 ],
          "rotation": [ 47.5, 0.0, 0.0 ],
          "scale": [ 1.0, 1.0, 1.0 ]
        }
      }
    },
```
置き換え後（`Camera` の後ろに `CameraFollow` を足す）:
```json
    {
      "name": "Camera",
      "components": {
        "Camera": {
          "active": true,
          "far": 1000.0,
          "fov": 60.6,
          "near": 0.1
        },
        "CameraFollow": {
          "target": "player",
          "pivot": [ 0.0, 0.0, 0.0 ],
          "distance": 14.0,
          "pitchDegrees": 50.0,
          "yawDegrees": 0.0,
          "startBehind": false,
          "look": "",
          "followSeconds": 0.1,
          "avoidWalls": false
        },
        "Transform": {
          "position": [ 0.0, 8.05, -11.4 ],
          "rotation": [ 47.5, 0.0, 0.0 ],
          "scale": [ 1.0, 1.0, 1.0 ]
        }
      }
    },
```
| キー | なぜこの値か |
|---|---|
| `target: "player"` | 名前で追う相手を指す（大文字小文字も合わせる。シーンの名前は小文字の `player`） |
| `pitchDegrees: 50` / `distance: 14` | 今のカメラ（47.5 度・約 14 m）とほぼ同じ見え方。好みで変えてよい |
| `yawDegrees: 0` / `startBehind: false` | いつも南（-Z）から北（+Z）を見る。プレイヤーが振り向いてもカメラは回らない |
| `look: ""` | 回す操作を使わない（既定は `"Look"`。新しい表に `Look` は無いが、空にしておくと意図がはっきりする） |
| `followSeconds: 0.1` | 少しだけ遅れて付いてくる（0 だとぴったり。動きが硬く見える） |
| `avoidWalls: false` | 壁の高さは 3 m あり、見下ろすカメラの光線が壁に当たると急に寄ってしまうため |

- **カメラの Transform は書き換わらない。** 追った姿勢は見せるだけなので、`position` / `rotation` は残しておいてよい（`CameraFollow` を外すとこの場所に戻る）。
- `"systems"` は直さなくてよい（`Camera` はもう Transform と Collision の後にある）。

## 手順 4. 自動テストの台本を1本足す
**新しいファイル** `Games/Sandbox/resources/tests/shooter_move.json`:

```json
{
  "description": "全方位シューティング ① 移動: shooter.json の Move で右と奥へ動く・カメラが追う（回らない）",
  "scene": "AL4_2_battle",
  "steps": [
    { "wait": 0.3 },
    { "expect": "camera.state", "args": {}, "at": "used", "equals": "Camera" },
    { "expect": "camera.state", "args": {}, "at": "cameras.Camera.follow.yaw", "near": 0, "tolerance": 0.01 },

    { "log": "Move right for 0.3 s (12.5 m/s): about 3.75 m to the right" },
    { "do": "input.press", "args": { "action": "Move", "axis": [ 1, 0 ], "seconds": 0.3 } },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.0", "greater": 3.0 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.2", "near": 0.0, "tolerance": 0.05 },

    { "log": "Move up = away from the camera (+Z)" },
    { "do": "input.press", "args": { "action": "Move", "axis": [ 0, 1 ], "seconds": 0.3 } },
    { "wait": 0.4 },
    { "expect": "entity.get", "args": { "name": "player" }, "at": "worldPosition.2", "greater": 3.0 },

    { "log": "the camera followed the player and did not turn" },
    { "wait": 0.5 },
    { "expect": "camera.state", "args": {}, "at": "cameras.Camera.follow.pivot.0", "greater": 3.0 },
    { "expect": "camera.state", "args": {}, "at": "cameras.Camera.follow.yaw", "near": 0, "tolerance": 0.01 },
    { "screenshot": "logs/tests/shooter_move.png" }
  ]
}
```
- `CharacterBody` に `drag: 6` があるので、離したあとも少し滑る。そのため距離はぴったりではなく `greater` で見ている。
- `input.press` は OS を通さないので、テスト中にキーボードを触っても混ざらない。

---

## 軽い解説
- 入力は3段で流れる: **`PlayerInput`（キーとパッドを読んで生の値を書く）→ `InputCommand`（押した瞬間などの判定を作る）→ 使う側（`CommandMove`・C#）**。シーンの `"systems"` の先頭がこの順に並んでいるのはそのため。② のマウスは、この1段目の `PlayerInput` に「マウスの読み方」を足すことになる。
- 割り当ての表は `InputMapLibrary` がファイルごとに1つ持ち、`InputCommand` は毎回の更新でそこから受け取る。だから Input Map Editor で直すと、**再生中でもすぐ効く**（押しっぱなしの状態は操作の名前で引き継がれる）。遊びながら割り当てを試せる。
- `CommandMove` は速さを直接 Transform に足さず、`CharacterBody` に `RequestMove` で頼む。壁で止まるのは CharacterBody の仕事（`docs/design/character.md`）。

## 確かめ方
1. ビルドは要らない（JSON とエディタの操作だけ）。シーンの JSON を手で直したら、シーンを開き直すと読み直される。
2. 自動テスト（`Games/Sandbox` で。終了コード 0 で全部通った）:
   ```
   generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests
   ```
   結果は `Games/Sandbox/logs/test.json`、絵は `logs/tests/shooter_move.png`。
3. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png`（終了コード 0 ＝ 問題が 0）。
4. 手で触る: AL4_2_battle を開いて再生。WASD・左スティックで動く／カメラが付いてくる／J・RT で1発ずつ撃てる（向きは進む向き）。Space・LT はまだ何も起きない（④ で作る）。

## 手引き・文書の直し
- この回はエンジンの仕組みを足していないので、手引き・設計文書・`docs/history.md` の直しは要らない。
- ② でマウスの割り当てを足すときに、`docs/guide/06_input.md`・`docs/design/input_map_editor.md`・`docs/history.md` を直す。`Mouse.*` を表に足したら、`InputMap::FindTriggeredControl`（押して決める）と `ControlNames`（右クリックの一覧）にも拾い方を足す（`input_map_editor.md` の「気をつけること」）。
