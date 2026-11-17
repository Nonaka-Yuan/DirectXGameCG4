# C# スクリプト（なぜ C# か・境目は関数の表2枚・Behaviour と ScriptSystem・入れ替え）

2026-11-17 にまとめた。作り替え（2026-10-29〜）で決めてきた C# の組み込みの「なぜ」を1か所に集めた物。
C# から使える API の一覧と細かい決まり・ハマりどころは `project/EwanEngine/Scripting/CLAUDE.md`、ゲームを作る人向けの書き方は手引き（`docs/guide/`）。

## なぜ C# か
- **C++ を書くのは「エンジンに機能を足すとき」だけにするため**（直下の CLAUDE.md の目標）。ゲーム固有の振る舞い（操作・敵の考え・ゲームのルール）は C# に書く。
- C# なら、ゲームを動かしたまま書き換えて入れ替えられる（下の 4）。C++ のビルドと起動し直しを待たずに手触りを詰められる。
- Unity と同じ書き方（`Behaviour`・`Start` / `Update`・`[SerializeField]`）にして、覚えることを減らす。

## 1. C++ と C# の境目は関数の表2枚だけ
- `Scripting/ScriptInterop.h`（C++）と `Scripting/Managed/Interop.cs`（C#）が1対1。C# から呼ぶ C++ の関数の表（`NativeApi`）と、C++ から呼ぶ C# の関数の表がある。
- 境目を渡るのは int / float / uint64_t / ポインタと、それだけでできた struct（`TransformData` など）。クラスはどちらの側も相手に見せない。文字列は UTF-8 のバイト列。
- 表に足すときは、両方の末尾に同じ順で足す。
- **なぜ**: .NET を hostfxr で起動して関数の番地を受け渡す形は、型の自動変換が無い。境目を細くしておけば、壊れたときに見る所が2枚の表だけで済み、エンジンの C++ の中身を変えても C# の API はそのまま残せる。

## 2. 主は Behaviour、数が多い物は ScriptSystem
| 形 | 何か | シーンの JSON |
|---|---|---|
| `Behaviour` | スクリプト＝部品（Unity 風）。1体ごとの `Start` / `Update` / `OnHitEnter` / `OnUIAction` | 部品として名前で書く。`"systems"` の `"Behaviours"` の位置で回る |
| `ScriptSystem` | C# で書くシステム。部品を全部回す | `"systems"` に名前で書く |

- Behaviour は `docs/design/ecs.md` の原則 2 の例外（振る舞いを持ってよい部品）。数が少なく、1体ずつの特別な処理を書く場所だから。
- 数が多い物・エンジン寄りの処理は ScriptSystem（原則 3「全部に対して書く」）。
- **保存されるのは public と `[SerializeField]` のフィールドだけ**（Unity と同じ）。それがそのまま Inspector の欄と JSON のキーになる。

## 3. C# から触るのは「名前」と「番号」
- C# の `Entity` は番号（`Entity.Id`）だけを持つ struct。C++ の `Entity*` は渡さない（`docs/design/ecs.md` の原則 1）。
- 出す物はプレハブの名前（`World.Instantiate("Shot", ...)`）、移る先はシーンの名前・出口の名前（`Scene.Load` / `Scene.Exit`）、鳴らす音・出すエフェクトもファイルの名前。中身は JSON に置く。
- 構造を変える頼み（出す・消す・シーンを移る）は予約で、更新の区切りで実行される。
- **なぜ**: 入れ替え（下の 4）・シーンの読み直しで C++ の物は作り直される。番号と名前なら作り直した後も同じ物を指せる。

## 4. 動かしたまま入れ替える（Release 以外）
- ゲームの `scripts/` の .cs を見張り、変わったら裏で `dotnet build` → 更新の頭でシーンを JSON に写し、読み込み口ごと C# を差し替えて、JSON から作り直す。
- ゲームの C# は**捨てられる読み込み口**にバイト列から読む（dll のファイルを掴まない）。エンジンの API の dll は全体で1つを共有する。
- **なぜ**: 保存と同じ JSON で写すので、「入れ替えで残る物 ＝ 保存される物」になり、決まりが1つで済む。static の値やフィールドに持った C# のオブジェクトは消えるので、シーンをまたぐ値は `GameState` に置く。
- エンジン側の C#（`EwanEngine.Scripting`）を変えたときは起動し直す（共有の dll は入れ替えられない）。

## 5. 例外は境目を越えさせない
- C# の入口は全部 try で受ける。例外を出した Behaviour・システムは止めて `Debug.LogError` で出す（C++ の `ReportProblem` に届き、起動テストの「問題」の数に入る）。
- **なぜ**: 例外が C++ 側へ抜けるとプロセスごと落ちる。ゲームのスクリプトの間違いでエディタが落ちないようにし、しかも見落とさないように「問題」として数える。

## 6. C# の中で守ること
- **ロジックは描画に依存させない。** アニメーションの長さ・終わったか・骨の位置は読めない（挙動の根拠は JSON の秒・フレーム）。
- **AI も人も `InputCommand` を出す。** AI は `entity.SetInput` で入力元になる。
- 時間は `Time.DeltaTime`（毎秒の値 × DeltaTime）か `Time.FrameDelta`（フレームで数える）。
