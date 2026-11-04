using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Jump" を押すと跳ね、素早く2回押すと1回転する。跳ねさせたいエンティティに付ける部品です。
/// </summary>
/// <remarks>
/// シーンの JSON で <c>"BoxHop": { "jumpSpeed": 13.2 }</c> のように付けます。
/// public なフィールドは保存され、インスペクタで変えられます。それ以外（跳ねている途中の速さなど）は保存されません。
/// 動かすには "systems" に "Behaviours" を（Transform より前に）並べてください。
/// </remarks>
public sealed class BoxHop : Behaviour
{
    /// <summary>跳んだ瞬間の上向きの速さ（毎秒）</summary>
    public float jumpSpeed = 13.2f;
    /// <summary>重力（毎秒毎秒）</summary>
    public float gravity = 43.2f;
    /// <summary>1回転にかけるフレーム数（1フレーム ＝ 1/60 秒のゲームの時間。スローなら遅く回る）</summary>
    public float spinFrames = 24.0f;
    public string jumpAction = "Jump";
    /// <summary>着地したときに足元に出すエフェクト（resources/effects/）。空なら出さない</summary>
    public string landEffect = "land_ring";
    /// <summary>跳んだとき・着地したときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string jumpSound = "jump";
    public string landSound = "land";
    /// <summary>足元が中心からどれだけ下か（箱の半分）。エフェクトを地面の少し上に出す</summary>
    public float footOffset = 0.48f;

    float groundY;
    float velocityY;
    bool inAir;
    /// <summary>回転を始めてから進んだフレーム数（回っていなければ負）</summary>
    float spinFrame = -1.0f;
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
            if (jumpSound.Length > 0) { Audio.Play(jumpSound, t.Position); }
        }
        if (jump.DoubleTap && spinFrame < 0.0f)
        {
            spinFrame = 0.0f;
        }

        if (inAir)
        {
            // 速さは毎秒なので、この更新で進んだ秒を掛ける（スロー・ヒットストップが効く）
            float dt = Time.DeltaTime;
            t.Position.Y += velocityY * dt;
            velocityY -= gravity * dt;
            if (t.Position.Y <= groundY)
            {
                t.Position.Y = groundY;
                inAir = false;
                if (landSound.Length > 0) { Audio.Play(landSound, t.Position); }
                if (landEffect.Length > 0)
                {
                    Effect.Play(landEffect, new Vector3(t.Position.X, groundY - footOffset, t.Position.Z));
                }
            }
        }

        if (spinFrame >= 0.0f)
        {
            // 前に1回転（自分の X 軸回り）。向いている方角はそのまま。終わったら方角だけの回転に戻す
            if (spinFrame == 0.0f)
            {
                Vector3 f = t.Forward;
                spinYaw = MathF.Atan2(f.X, f.Z);
            }
            // フレームで数える（格闘の発生フレームと同じ数え方）。等速なら 1 ずつ、スローなら少しずつ
            spinFrame += Time.FrameDelta;
            float angle = MathF.Tau * spinFrame / MathF.Max(spinFrames, 1.0f);
            Quaternion yaw = Rotations.AxisAngle(Vector3.UnitY, spinYaw);
            t.Rotation = spinFrame >= spinFrames
                ? yaw
                : Rotations.Then(Rotations.AxisAngle(Vector3.UnitX, angle), yaw);
            if (spinFrame >= spinFrames) { spinFrame = -1.0f; }
        }

        Transform = t;
    }
}
