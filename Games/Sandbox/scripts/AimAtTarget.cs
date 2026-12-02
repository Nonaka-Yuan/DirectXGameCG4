using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 決めた相手の方へ "Aim" を入れる、いちばん小さい AI。向きを変えるのは AimFacing（人の右スティックと同じ道）。
/// </summary>
/// <remarks>入れるのは世界の向き (x, z)。受ける AimFacing は cameraRelative を false にする</remarks>
public sealed class AimAtTarget : Behaviour
{
    /// <summary>狙う相手の名前</summary>
    public string target = "player";
    public string aimAction = "Aim";

    public override void Update()
    {
        if (World.Find(target) is not Entity other) { return; }
        Vector3 d = other.Transform.Position - Transform.Position;
        Vector2 flat = new(d.X, d.Z);
        if (flat.LengthSquared() < 1e-6f) { return; }
        Entity.SetInput(aimAction, Vector2.Normalize(flat));
    }
}
