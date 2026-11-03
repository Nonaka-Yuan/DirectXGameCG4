# 13. 確かめる

（2026-11-03 時点）

## 自動テストの台本
「押す → 待つ → 確かめる」を JSON に書いておくと、エンジンの中で流して合否を出す。挙動を変えたら流して、前にできていたことが壊れていないかを見る。
```json
{
  "description": "Fire で撃つとコインに当たり、点数が増える",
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
- 置き場所は `resources/tests/*.json`。流すのはゲームのフォルダ（`Games/<名前>/`）で、exe は `generated/outputs/EwanEditor/<構成>/EwanEditor.exe`:
```bash
EwanEditor.exe -game Sandbox -test resources/tests
```
- 終了コード 0 なら全部通った。結果は `logs/test.json`。比べ方は `equals`・`near`（`tolerance`）・`greater`・`less`・`contains`・`error`。
- GitHub の CI（Development）でも毎回流れる。

## 起動テスト
```bash
EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png
```
起動して 120 フレーム回し、「問題」（`Debug.LogError` など）が 0 なら合格。最後の絵を PNG に書く。

## 外からの操作の窓口
動いているエンジンに、別の窓から命令を送れる（Debug / Development）。
```bash
node project/tools/ewan/ewanctl.mjs entity.get '{"name":"Box"}'
node project/tools/ewan/ewanctl.mjs input.press '{"action":"Jump","seconds":0.0167}'
node project/tools/ewan/ewanctl.mjs screenshot '{"path":"logs/now.png"}'
node project/tools/ewan/ewanctl.mjs effect.play '{"effect":"barrier","position":[0,1.2,0]}'
```
命令の一覧は `help` か `docs/design/remote_console.md`。

## くわしく
`docs/design/tests.md`・`docs/design/remote_console.md`
