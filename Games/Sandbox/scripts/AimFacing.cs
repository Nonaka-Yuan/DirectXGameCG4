using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Aim"（2軸）の向きへ体を向ける。入れていないときは、最後に向いた向きのまま。
/// </summary>
/// <remarks>
/// 人の Aim はスティックと同じ「カメラから見た2軸」（x が右・y が画面の奥）。
/// 右スティックでも、マウス（Mouse.Aim）でも同じ値が来るので、ここは区別しない。
/// AI（AimAtTarget）は世界の向き (x, z) を入れるので、cameraRelative を false にする（CommandMove と同じ決まり）。
/// </remarks>
public sealed class AimFacing : Behaviour
{
    public string aimAction = "Aim";
    /// <summary>これより短い入力は無視する（スティックを離す途中で向きがぶれないように）</summary>
    public float deadZone = 0.3f;
    /// <summary>true: Aim をカメラから見た2軸として読む（人）。false: 世界の (x, z) として読む（AI）</summary>
    public bool cameraRelative = true;
    /// <summary>1秒に回れる角度（度）。0 なら、すぐその向きになる</summary>
    public float turnDegreesPerSecond = 0.0f;

    public override void Update()
    {
        Vector2 aim = Input(aimAction).Axis;
        if (aim.LengthSquared() < deadZone * deadZone) { return; }

        // Y 軸回りに回すと、前（+Z）が (sin, cos) を向く（CommandMove の faceMove と同じ）
        Vector3 dir = cameraRelative ? CameraPlane.ToWorld(aim) : new Vector3(aim.X, 0.0f, aim.Y);
        float yaw = MathF.Atan2(dir.X, dir.Z);
        Transform t = Transform;
        if (turnDegreesPerSecond > 0.0f)
        {
            // 今の向きから、回れる分だけ近づける（近い回り方で）
            Vector3 f = t.Forward;
            float current = MathF.Atan2(f.X, f.Z);
            float delta = MathF.IEEERemainder(yaw - current, MathF.Tau);
            float maxStep = turnDegreesPerSecond * (MathF.PI / 180.0f) * Time.DeltaTime;
            yaw = current + Math.Clamp(delta, -maxStep, maxStep);
        }
        t.Rotation = Rotations.AxisAngle(Vector3.UnitY, yaw);
        Transform = t;
    }
}
