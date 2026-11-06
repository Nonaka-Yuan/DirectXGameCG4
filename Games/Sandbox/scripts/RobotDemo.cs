using EwanEngine;

namespace Sandbox;

/// <summary>
/// アニメーションの見本。待機 → 走る → 走りながら手を振る、を順に流す（scenes/robot）。
/// </summary>
/// <remarks>
/// どのクリップを流すかは C# が名前で言う。時間はここの値（秒）で決めて、クリップの長さは読まない。
/// </remarks>
public sealed class RobotDemo : Behaviour
{
    public float idleSeconds = 2.0f;
    public float runSeconds = 2.0f;
    public float waveSeconds = 2.0f;

    float elapsed;
    int phase;

    public override void Start()
    {
        Entity.PlayAnimation("Idle");
    }

    public override void Update()
    {
        elapsed += Time.DeltaTime;
        float limit = phase == 0 ? idleSeconds : phase == 1 ? runSeconds : waveSeconds;
        if (elapsed < limit) { return; }
        elapsed = 0.0f;
        phase = (phase + 1) % 3;
        switch (phase)
        {
            case 0:
                Entity.StopUpperAnimation();
                Entity.PlayAnimation("Idle");
                break;
            case 1:
                Entity.PlayAnimation("Run");
                break;
            default:
                Entity.PlayUpperAnimation("Wave", "chest", loop: true);
                break;
        }
    }
}
