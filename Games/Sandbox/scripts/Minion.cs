using EwanEngine;

namespace Sandbox;

/// <summary>
/// 歩いてくる雑魚の決まり。ボスに触れたら消える（ボスに飲まれる）・床から落ちたら消える。
/// 歩くのは別の部品: AI の ChaseX が "Move" を入れ（x だけプレイヤーへ寄る）、CommandMove と CharacterBody が動かす（人の操作と同じ道）。
/// </summary>
/// <remarks>
/// 消えるのは Destroy だけ（倒されたのではないので、点もダメージの数も出さない）。
/// 落ちるのは、床の区画の外（消えた区画の上など）に押し出されたとき。
/// </remarks>
public sealed class Minion : Behaviour
{
    /// <summary>これより下へ落ちたら消える（m）</summary>
    public float killY = -10.0f;

    public override void Update()
    {
        if (Transform.Position.Y < killY)
        {
            Debug.Log($"[Sandbox] Minion: {Entity.Name} fell off the floor");
            Entity.Destroy();
        }
    }

    public override void OnHitEnter(Hit hit)
    {
        if (!hit.Other.Has("Boss")) { return; }
        Debug.Log($"[Sandbox] Minion: {Entity.Name} was swallowed by {hit.Other.Name}");
        Entity.Destroy();
    }
}
