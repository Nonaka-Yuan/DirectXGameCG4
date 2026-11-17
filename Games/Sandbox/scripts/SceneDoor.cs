using EwanEngine;

namespace Sandbox;

/// <summary>
/// 触れると、ゲームの流れ（resources/game_flow.json）の出口を通って別のシーンへ移る扉。行き先は Game Flow Editor の線が決める。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/Door.json に付けてある。Collider の hits に "Player" を書いてあるので、Box が触れると OnHitEnter が来る。
/// どこから来たかと、移った回数は GameState に残す（宣言は game_flow.json の values）。
/// </remarks>
public sealed class SceneDoor : Behaviour
{
    /// <summary>通る出口の名前（Game Flow Editor の線の名前）</summary>
    public string exit = "door";

    bool used;

    public override void OnHitEnter(Hit hit)
    {
        // 暗転している間も当たり続けるので、1回だけ
        if (used || exit.Length == 0) { return; }
        used = true;
        GameState.SetString("cameFrom", Scene.Name);
        GameState.SetInt("doorsUsed", GameState.GetInt("doorsUsed") + 1);
        Debug.Log($"[Sandbox] {Scene.Name} exit {exit}");
        Scene.Exit(exit);
    }
}
