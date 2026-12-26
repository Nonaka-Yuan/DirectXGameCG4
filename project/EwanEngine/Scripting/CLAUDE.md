# C# スクリプトの約束（`project/EwanEngine/Scripting/`）

C# の組み込み（C++ 側）と `Managed/`（C# 側の API）。全体の決まりはリポジトリ直下の CLAUDE.md、なぜこの形かは `docs/design/scripting.md`。

- .NET 10 を **hostfxr** で起動する（1プロセスに1回）。`nethost.dll` はスクリプトを使うときだけ `LoadLibrary` する（C# を使わないゲームは dll 無しで動く）。
- **C++ と C# の境目は関数の表2枚だけ。`ScriptInterop.h` と `Managed/Interop.cs` は1対1。片方だけ変えると壊れる。** 境目を渡るのは int / float / ポインタだけ。表に足すときは両方の末尾に同じ順で足す。
- **C++ のスクリプト（`docs/design/scripting_cpp.md`）も同じ表2枚を使う。** 表に足すときは、`ScriptInterop.h`・`Managed/Interop.cs` に加えて `Cpp/EwanScript.h` と `Cpp/ScriptModule.cpp` の API も足す。
- `Cpp/` の中は**ゲームの DLL に入る側**。`EwanEngine.vcxproj` に足さない。エンジンのクラスを include しない（使ってよいのは `ScriptInterop.h`・`MyMath`・nlohmann/json）。
- DLL を捨てる前に、必ずスクリプトを全部壊す（`UnloadScripts` の順番）。
- C# と C++ の間では `GetComponent` できない（番号が組ごとに別）。同じ名前の部品は C++ が勝つ。
- **境目を越えて例外を出さない。** C# の入口は全部 try で受ける。例外を出した Behaviour・システムは止めて `Debug.LogError` で出す（C++ の `ReportProblem` に届き、起動テストで数えられる）。
- 主は **Unity 風の `Behaviour`（スクリプト＝部品）**。数が多い物やエンジン寄りの処理は `ScriptSystem`。どちらもシーンの JSON に名前で書く。Behaviour は `"systems"` の `"Behaviours"` の位置で回る。
- **保存されるのは public と `[SerializeField]` のフィールドだけ**（Unity と同じ）。それ以外はシーンの読み直し・入れ替えで消える。
- ゲームの C# は**捨てられる読み込み口**にバイト列から読む（dll を掴まない）。エンジンの API の dll は全体で1つを共有する（別に読むと型が別物になる）。
- **実行中の入れ替え**（Release 以外）: ゲームの `scripts/` の .cs を見張り、裏で `dotnet build` → `game_scripts/<ゲーム>/hot/` に出す → 更新の頭でシーンを JSON に写して差し替える。**エンジン側の C#（EwanEngine.Scripting）を変えたら起動し直す。**
- エディタからスクリプトを開く・作るのは `ScriptFiles`（`docs/design/editor.md`）。
- **.NET は exe の隣の `dotnet/` を先に使う**（配ったフォルダ。無ければ PC に入っている .NET）。ゲームの C# は csproj が無ければ作ってある dll を読み、`dotnet` の無い PC では作り直さない（`docs/design/games.md` の「配る」）。
- エンジンの C#（API）は exe の vcxproj（`EwanEditor.vcxproj`）が `Scripting.targets` でビルドして exe の隣の `scripts/` に置く。**ゲームの C#（`Games/<名前>/scripts/*.csproj`）は、ゲームを開くときに ScriptHost が `dotnet build` して exe の隣の `game_scripts/<ゲーム>/` に出す**（`docs/design/games.md`）。
- 時間は `Time`（`DeltaTime`・`FrameDelta`・`UnscaledDeltaTime`・`TimeScale`・`HitStop(frames)`）。Host が Update / Draw の頭で今の World を入れる（`Time.CurrentWorld`）。境目は `NativeApi.GetTime` / `SetTimeScale` / `HitStop`。
- 回転を組み合わせるときは `Rotations`（System.Numerics の掛け算は決まりが違う）。
- 当たりは Behaviour の `OnHitEnter` / `OnHitStay` / `OnHitExit(Hit)`（Update の直前に呼ぶ）。書いていない型には当たりを聞きに行かない（`Host.ReceivesHits`。型を覚える表は Unload で空にする。空にしないと読み込み口が捨てられない）。
- エンティティを出す・消すのは `World.Instantiate("プレハブ名", 位置, 回転)` と `entity.Destroy()`（境目は `NativeApi.Instantiate` / `Destroy`）。何を出すかは名前で選び、中身はプレハブの JSON に置く。
- シーンの切り替えは `Scene.Load("名前")`（暗転あり。予約）・`Scene.Exit("出口")`（ゲームの流れの線の先へ）・`Scene.Name`・`Scene.Reload()`。シーンをまたぐ値は `GameState`（static は入れ替えで消えるので使わない）。境目は `NativeApi.LoadScene` / `ExitScene` / `GetSceneName` / `GetGameState` / `SetGameState` / `ClearGameState`（`docs/design/scenes.md`・`game_flow.md`）。
- カメラは `Camera.Shake(強さ, 秒)`・`Camera.Position` / `Forward` / `FovDegrees`（読むだけ）・`entity.SetCameraPriority(n)`。境目は `NativeApi.CameraShake` / `GetCamera`（`docs/design/camera.md`）。
- エフェクトは `Effect.Play("名前", 位置, 回転)`（終わったら消えるエンティティを作る）・`Effect.Stop(entity)`。境目は `NativeApi.PlayEffect` / `StopEffect`（`docs/design/effects.md`）。
- 画面の効果の演出は `PostEffects.Kick("radialBlur", 強さ, 秒)`・`Flash(色, 強さ, 秒)`・`Clear()`（部品の値は書き換えない上乗せ。今の強さは読ませない）。境目は `NativeApi.PostKick` / `ClearPostKicks`（`docs/design/rendering.md`）。
- アニメーションは `entity.PlayAnimation("名前", 秒)`・`PlayUpperAnimation`・`StopUpperAnimation`（中は `SetComponentJson`。新しい境目は無い）。長さや終わったかは読めない（`docs/design/animation.md`）。
- 音は `Audio.Play("名前", 位置)`・`Audio.Stop(番号)`・`Audio.SetGroupVolume`、BGM は `Music.Play("名前", 秒)`・`Music.Stop`。境目は `NativeApi.PlayAudio` など（`docs/design/audio.md`）。
- 画面の文字は `entity.SetText("...")`、ゲージは `entity.SetFill(0〜1)`、UI の状態は `entity.SetUIState("open")`（どれも JSON で書き換える。変わったときだけ呼ぶ）。UI の動きは `PlayUIMotion` / `StopUIMotion` / `ShowUI` / `HideUI`、パッド・キーで選ぶのは `FocusUI` / `ClearUIFocus`（境目は `NativeApi.UICommand` 1つ。番号で頼みを分ける）。ボタンは Behaviour の `OnUIAction(action, source)`（押した物と親・祖先に届く。Update の直前。書いていない型には聞きに行かない `Host.ReceivesUIActions`。境目は `NativeApi.GetUIActions`）。
- **ゲームの C# で、自分のクラスへ `JsonSerializer.Deserialize` しない。** 型の情報が残って読み込み口を捨てられなくなり、入れ替えで `[Problem] old scripts are still referenced` が出る（2026-11-06）。`JsonNode` で読む。辞書（`Dictionary<string, float>` など BCL の型）を書き出すのはよい。
- 部品どうしは `entity.GetComponent<T>()` で直接呼ぶ（境目は `NativeApi.GetBehaviours`。番号を貰って C# 側の表から型で探すので、基底クラスやインターフェースでも取れる）。取った部品にはエンティティを入れてから返す（相手の Update がまだでも使えるように）。
- 探すのは `World.Find`・`entity.FindChild`（プレハブの付け直しの名前 `Hitbox#2` も `Hitbox` で）・`entity.Parent`。光線と範囲は `Physics`（`docs/design/collision.md`）。
- AI の入力元は `entity.SetInput`（境目は `NativeApi.SetActionSource`）。歩く物は `entity.Character`（`docs/design/character.md`）。
- `Host.cs` で `[UnmanagedCallersOnly]` の付いた関数の前に何かを足すときは、属性の下に入れない（属性がフィールドに付いてビルドが止まる）。
