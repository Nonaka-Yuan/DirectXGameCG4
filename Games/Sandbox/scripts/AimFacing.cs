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

        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Vector3 dir = CameraPlane.ToWorld(aim);
        Transform t = Transform;
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(dir.X, dir.Z));
        Transform = t;
    }
}
