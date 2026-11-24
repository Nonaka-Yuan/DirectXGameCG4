using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Aim"（2軸）の向きへ体を向ける。入れていないときは、最後に向いた向きのまま。
/// </summary>
/// <remarks>
/// Aim はスティックと同じ「カメラから見た2軸」（x が右・y が画面の奥）。
/// 右スティックでも、マウス（Mouse.Aim）でも、AI の SetInput でも同じ値が来るので、ここは区別しない。
/// </remarks>
public sealed class AimFacing : Behaviour
{
    public string aimAction = "Aim";
    /// <summary>これより短い入力は無視する（スティックを離す途中で向きがぶれないように）</summary>
    public float deadZone = 0.3f;

    public override void Update()
    {
        Vector2 aim = Input(aimAction).Axis;
        if (aim.LengthSquared() < deadZone * deadZone) { return; }

        // カメラの前を地面に落とす（真下を向いたカメラなら世界の奥 +Z）
        Vector3 f = Camera.Forward;
        Vector2 forward = new(f.X, f.Z);
        forward = forward.LengthSquared() > 1e-6f ? Vector2.Normalize(forward) : Vector2.UnitY;
        // 左手系（+X が右・+Y が上・+Z が奥）では、前 (x, z) の右は (z, -x)
        Vector2 right = new(forward.Y, -forward.X);

        // 2軸 → 地面の向き（X が世界の x、Y が世界の z）。CommandMove と同じ組み立て
        Vector2 dir = right * aim.X + forward * aim.Y;

        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Transform t = Transform;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(dir.X, dir.Y));
        Transform = t;
    }
}
