using EwanEngine;

namespace Sandbox;

/// <summary>
/// 押されたボタンの action をそのまま出口の名前にして、ゲームの流れの出口を通る。メニューの親に1本付ければ、中のボタンを全部受ける。
/// </summary>
/// <remarks>
/// ボタンを足すときは、ボタンの action と、Game Flow Editor のこのシーンの同じ名前の線を足すだけ（C# は書かない）。
/// </remarks>
public sealed class ExitOnButton : Behaviour
{
    /// <summary>出口を通ったときに鳴らす音（場所なし）。空なら鳴らさない</summary>
    public string submitSound = "ui_decide";

    bool leaving;

    public override void OnUIAction(string action, Entity source)
    {
        // 暗転の間に2回押されても1回だけ。無い出口なら false（問題として出る）なので、もう一度押せる
        if (leaving) { return; }
        leaving = Scene.Exit(action);
        if (leaving && submitSound.Length > 0) { Audio.Play(submitSound); }
    }
}
