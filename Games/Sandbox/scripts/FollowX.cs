using EwanEngine;

namespace Sandbox;

/// <summary>
/// 決めた相手（target）の x に合わせて横へ動く（y と z と向きはそのまま）。どこまで進んでも下に敷いてある、大きな背景（海の水面など）に付ける。
/// </summary>
/// <remarks>
/// 見た目だけ。当たりは持たせない。相手が動いた後に合わせるのは次の更新なので 1 フレーム遅れるが、一色の大きな板なので見えない。
/// </remarks>
public sealed class FollowX : Behaviour
{
    /// <summary>x を合わせる相手の名前</summary>
    public string target = "player";

    public override void Update()
    {
        if (World.Find(target) is not Entity followed) { return; }
        float x = followed.Transform.Position.X;
        Transform t = Transform;
        if (t.Position.X == x) { return; }
        t.Position = t.Position with { X = x };
        Transform = t;
    }
}
