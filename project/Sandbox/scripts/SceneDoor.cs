using EwanEngine;

namespace Sandbox;

/// <summary>
/// 触れると別のシーンへ移る扉。行き先はシーンの名前（resources/scenes/ のファイル名）。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/Door.json に付けてある。Collider の hits に "Player" を書いてあるので、Box が触れると OnHitEnter が来る。
/// どこから来たかと、移った回数は GameState に残す（シーンを替えても消えない値の置き場所）。
/// </remarks>
public sealed class SceneDoor : Behaviour
{
    /// <summary>行き先のシーンの名前</summary>
    public string scene = "";

    bool used;

    public override void OnHitEnter(Hit hit)
    {
        // 暗転している間も当たり続けるので、1回だけ
        if (used || scene.Length == 0) { return; }
        used = true;
        GameState.SetString("cameFrom", Scene.Name);
        GameState.SetInt("doorsUsed", GameState.GetInt("doorsUsed") + 1);
        Debug.Log($"[Sandbox] {Scene.Name} -> {scene}");
        Scene.Load(scene);
    }
}
