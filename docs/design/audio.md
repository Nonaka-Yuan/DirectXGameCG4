# 音（`GameAudio`・`AudioSource`・BGM・音量のグループ）

ゲームの音を、名前で鳴らす仕組み。音を出す土台は前からある `Audio/Audio`（XAudio2）で、その上に `ECS/Audio/GameAudio` を載せた。

## 決めたこと（2026-11-04 にユーザーと）
- **ファイルの名前で呼ぶ。必要な音だけ設定を書く。** `resources/sounds/hit.wav` は `"hit"`。音量のばらつきなどを決めたいときだけ隣に `hit.sound.json` を置く。エフェクトと同じ呼び方で、音を足すだけなら JSON は要らない。
- **場所のある音は距離と左右まで。** ドップラーと反響は入れない。
- **時間は音ごとに選ぶ。既定はゲームの時間に従わない。** ヒットストップの最中に音が切れると変なので。スローで低くしたい音だけ `"time": "game"`。エディタの一時停止では全部止まる。
- 作る物は C# と部品・BGM の切り替え・音量のグループ・エディタの試聴。

## 形
```
resources/sounds/**/hit.wav（.mp3 .m4a も） ＋ hit.sound.json（無くてもよい）
        ↓ 名前で引く・読んだら覚える・書き換えを見て読み直す
GameAudio（シーンではなくゲームが持つ。DataDrivenGame が Initialize / Update / Shutdown を呼ぶ）
   Play・Stop・PlayMusic・StopMusic・SetGroupVolume・Preview
        ↑ C# の Audio.Play / Music.Play          ↑ AudioSource 部品（Audio システムが鳴らす）
        ↓
Audio（XAudio2）: 音 → グループ（サブミックス。2チャンネル）→ マスター
```
- **シーンではなくゲームが持つ**のは、BGM がシーンをまたいで鳴り続けるため。同じ曲を `PlayMusic` しても何も起きないので、次のシーンも同じ曲を指していれば途切れない。
- **音は聞こえるだけ。** ゲームのロジックは音の状態を読まない（同じ入力なら同じ結果を保つ）。乱数もゲームとは別の物を使う。
- 音を出せない環境（CI）でも、**鳴っている扱いと長さは同じように進む**（XAudio2 の番号が 0 なら、残りの秒だけ数える）。だから台本がどこでも同じように通る。

## 音の設定（`名前.sound.json`。全部省ける）
```json
{ "volume": { "random": [0.5, 0.7] }, "pitch": { "random": [0.95, 1.05] }, "group": "se",
  "maxVoices": 8, "loop": false, "spatial": true, "minDistance": 2, "maxDistance": 40, "time": "realtime" }
```
| キー | 中身 | 既定 |
|---|---|---|
| `volume` / `pitch` | 数か `{"random": [a, b]}`（鳴らすたびに変わる。同じ音の繰り返しが耳につかない）。`pitch` は 2 で 1 オクターブ上で倍速 | 1 |
| `group` | 音量のグループ（名前は自由） | `"se"`（BGM は `"bgm"`） |
| `maxVoices` | この音を同時に鳴らす数。超えたら古い方を止める | 8 |
| `loop` | 繰り返す | false |
| `spatial` | 場所を渡されたら距離と左右を付ける。false ならどこでも同じ（UI の音） | true |
| `minDistance` / `maxDistance` | ここまで同じ音量（m）／ここで聞こえなくなる（m） | 2 / 40 |
| `time` | `"realtime"`（時間に従わない）か `"game"`（スローで低く遅く、ヒットストップで止まる） | `"realtime"` |

知らないキーは問題として報告する。書き換えると、次に鳴らす音から効く（鳴っている音は前のデータのまま鳴り終わる）。

## 決まり
- **聞く人はカメラ**（Render が最後に使ったカメラ。`EditorView`）。距離 `d` の音量は `((max - d) / (max - min))²`。左右はカメラの右向きとの内積で、すぐ近くの音は真ん中へ寄せる（飛ばないように）。
- **グループ**は XAudio2 のサブミックス（2チャンネル）。音量は `game.json` の `"audio": { "groups": { "bgm": 0.8 } }` が始めの値で、C# の `Audio.SetGroupVolume` か Audio パネルで変える。`"master"` は全体。
- **全体で 64 音まで。** 超えたら古い効果音から止める（BGM と繰り返しの音は残す）。
- **止まり方**: エディタの一時停止で全部止まり、再開で続きから。**再生を止めたら全部止める**（`PlayMode` と `EcsScene` が `StopAll`）。試聴だけは止めている間も鳴る。
- **`AudioSource`**: 繰り返しの音はエンティティが消えると止まる。1回だけの音は最後まで鳴る。`music` の物は BGM として鳴らし、消えても止まらない。
- `-test` と `-smoke` では全体の音量を 0 にする（テスト中に音を出さない）。

## 使い方
```csharp
Audio.Play("coin");                   // 場所なし
Audio.Play("hit", hit.Point);         // 場所あり（距離と左右）
uint id = Audio.Play("alarm");  Audio.Stop(id);
Music.Play("bgm_battle", 2.0f);       // 2 秒でつなぐ
Music.Stop(1.0f);
Audio.SetGroupVolume("bgm", 0.5f);    // 設定画面のスライダーに
```
シーンには `AudioSource` 部品（`sound`・`playOnStart`・`loop`・`volume`・`pitch`・`music`・`fadeSeconds`・`destroyWhenDone`）。**シーンの `"systems"` に `"Audio"`（Effects の後）が要る**（基本の形には入っている）。無いと AudioSource は鳴らない。C# の `Audio.Play` は鳴るが、スロー・一時停止を受け取らない。

窓口: `audio.list` / `audio.play {sound, position?, volume?, pitch?}` / `audio.stop {id?}` / `audio.music {sound?, fadeSeconds?}` / `audio.group {name, volume?}` / `audio.preview {sound}` / `audio.state`（鳴っている音の音量・左右・高さ）。

エディタ: Assets の Sound を選ぶと試聴。**Audio パネル**でグループの音量（「音量を保存」で `game.json` へ）・鳴っている音・音ごとの設定（「設定を保存」で `.sound.json` へ。既定と違う所だけ書き、全部既定ならファイルを消す）。

## 気をつけること
- **読むのは初めて鳴らすときで、全部を PCM にしてメモリに置く**（`Audio::SoundLoadWave`。同期）。長い BGM は読むときに少し止まる。ストリーミングはまだ無い。
- 再生の開始は更新の刻みに揃う（1/60 秒）。音は固定の刻みで渡す。
- 繰り返しの音を試聴すると、Audio パネルの「全部止める」まで鳴り続ける。
- Sandbox の音（`resources/sounds/`）は計算で作った仮の物（`project/tools/gen/gen_sounds.mjs`）。`resources/sounds/convoy/` は Convoy の音を写して名前を付け直した物（2026-12-09。全方位シューティングの BGM・射撃・被弾・爆発・回避・必殺技・決定）。
- 台本 `audio`（シーンの BGM とたき火・C# の音・左右と距離・長さで終わる・同時に鳴らす数・グループ・時間・BGM のつなぎ）。
- 旧 API のゲーム（Convoy）は `Audio` を直接使ったまま（グループを通らない）。

## まだ無いもの
- 長い曲のストリーミング、エフェクトのノードから音を鳴らす、ドップラーと反響、シーン切り替えの暗転に合わせた音量。
