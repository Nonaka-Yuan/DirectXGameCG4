using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Jump" を押すと跳ね、素早く2回押すと1回転する。跳ねさせたいエンティティに付ける部品です。
/// </summary>
/// <remarks>
/// シーンの JSON で <c>"BoxHop": { "jumpSpeed": 0.22 }</c> のように付けます。
/// public なフィールドは保存され、インスペクタで変えられます。それ以外（跳ねている途中の速さなど）は保存されません。
/// 動かすには "systems" に "Behaviours" を（Transform より前に）並べてください。
/// </remarks>
public sealed class BoxHop : Behaviour
{
    // 1フレームあたりの値（60fps基準）
    public float jumpSpeed = 0.22f;
    public float gravity = 0.012f;
    public int spinFrames = 24;
    public string jumpAction = "Jump";

    float groundY;
    float velocityY;
    bool inAir;
    int spinFrame = -1;
    /// <summary>回転し始めたときの向き（Y 軸回り）。回っている間はこの向きのまま前に転がる</summary>
    float spinYaw;

    public override void Start()
    {
        groundY = Transform.Position.Y;
    }

    public override void Update()
    {
        InputAction jump = Input(jumpAction);
        Transform t = Transform;

        // 押した瞬間に跳ぶ。2回目（ダブルタップ）は空中でも回転だけ足す
        if (jump.Pressed && !inAir)
        {
            velocityY = jumpSpeed;
            inAir = true;
        }
        if (jump.DoubleTap && spinFrame < 0)
        {
            spinFrame = 0;
        }

        if (inAir)
        {
            t.Position.Y += velocityY;
            velocityY -= gravity;
            if (t.Position.Y <= groundY)
            {
                t.Position.Y = groundY;
                inAir = false;
            }
        }

        if (spinFrame >= 0)
        {
            // 前に1回転（自分の X 軸回り）。向いている方角はそのまま。終わったら方角だけの回転に戻す
            if (spinFrame == 0)
            {
                Vector3 f = t.Forward;
                spinYaw = MathF.Atan2(f.X, f.Z);
            }
            ++spinFrame;
            float angle = MathF.Tau * spinFrame / Math.Max(spinFrames, 1);
            Quaternion yaw = Rotations.AxisAngle(Vector3.UnitY, spinYaw);
            t.Rotation = spinFrame >= spinFrames
                ? yaw
                : Rotations.Then(Rotations.AxisAngle(Vector3.UnitX, angle), yaw);
            if (spinFrame >= spinFrames) { spinFrame = -1; }
        }

        Transform = t;
    }
}
