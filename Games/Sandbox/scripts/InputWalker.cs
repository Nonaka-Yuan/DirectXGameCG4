using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 人の代わりに操作を入れる、いちばん小さい AI。動かす側（CommandMove・ジャンプ）は人の入力と区別しない。
/// </summary>
/// <remarks>walk は更新ごとに入れ続ける。jump を true にすると、1回押して離す。</remarks>
public sealed class InputWalker : Behaviour
{
    public Vector2 walk;
    public bool jump;
    public float jumpSpeed = 9.0f;
    public string moveAction = "Move";
    public string jumpAction = "Jump";

    public override void Update()
    {
        if (walk != Vector2.Zero) { Entity.SetInput(moveAction, walk); }
        if (jump)
        {
            Entity.SetInput(jumpAction, true);
            jump = false;
        }
        if (Input(jumpAction).Pressed && Entity.Character is CharacterBody body && body.IsGrounded)
        {
            Vector3 velocity = body.Velocity;
            velocity.Y = jumpSpeed;
            body.SetVelocity(velocity);
        }
    }
}
