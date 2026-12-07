using System.Text.Json.Nodes;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 決めた相手（プレイヤー）の x へだけ寄る AI。前（相手より右）からは approachSpeed、後ろ（相手より左）に回ったら chaseSpeed で追う。
/// x の差が stopRange 以内なら止まる（行ったり来たりしないように）。z は変えない（上下の列のまま）。
/// </summary>
/// <remarks>
/// 出すのは "Move" の入力だけ（AI も人も InputCommand だけを出す）。動かすのは CommandMove と CharacterBody。
/// CommandMove は入力の大きさ × speed で動くので、ここでは「欲しい速さ ÷ CommandMove.speed」を入れる。
/// CommandMove.speed は速いほう（chaseSpeed）以上にしておく（入力が 1 を超えないように）。
/// </remarks>
public sealed class ChaseX : Behaviour
{
    /// <summary>寄る相手（名前）</summary>
    public string target = "player";
    /// <summary>相手より右に居るとき、左へ寄る速さ（m/秒）</summary>
    public float approachSpeed = 1.2f;
    /// <summary>相手より左に居るとき、右へ追う速さ（m/秒。ボスと同じ）</summary>
    public float chaseSpeed = 2.5f;
    /// <summary>x の差がこれ以内なら止まる（m）</summary>
    public float stopRange = 0.5f;
    public string moveAction = "Move";

    /// <summary>CommandMove.speed（入力 1 のときの速さ）。始まったときに読む</summary>
    float moveSpeed;

    public override void Start()
    {
        string? json = Entity.GetComponentJson("CommandMove");
        moveSpeed = json is null ? 0.0f : JsonNode.Parse(json)?["speed"]?.GetValue<float>() ?? 0.0f;
        if (moveSpeed <= 0.0f) { Debug.LogError($"[Sandbox] ChaseX: {Entity.Name} needs CommandMove with speed more than 0"); }
        else if (MathF.Max(approachSpeed, chaseSpeed) > moveSpeed + 1e-4f)
        {
            Debug.LogError($"[Sandbox] ChaseX: {Entity.Name}: CommandMove.speed ({moveSpeed}) is less than the speeds here ({approachSpeed}, {chaseSpeed})");
        }
    }

    public override void Update()
    {
        if (moveSpeed <= 0.0f || World.Find(target) is not Entity who) { return; }
        float dx = who.Transform.Position.X - Transform.Position.X;
        if (MathF.Abs(dx) <= stopRange) { return; }
        float speed = dx < 0.0f ? approachSpeed : chaseSpeed;
        Entity.SetInput(moveAction, new System.Numerics.Vector2(MathF.Sign(dx) * speed / moveSpeed, 0.0f));
    }
}
