using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 攻撃を受ける側。当てた側（MoveRunner）が <see cref="TakeHit"/> を呼ぶ。
/// </summary>
/// <remarks>押されるのは CharacterBody があるときだけ（勢いの減り方は CharacterBody の drag）。</remarks>
public sealed class Health : Behaviour
{
    public float hp = 300.0f;
    /// <summary>のけぞりの残り（フレーム）</summary>
    public float stunFrames;
    public string idleClip = "Idle";
    public string hitClip = "Hit";
    /// <summary>体力を出す Label のエンティティの名前。空なら出さない</summary>
    public string label = "";

    float shownHp = float.NaN;

    /// <summary>攻撃を受ける。knockVelocity は押される速さ（m/秒）</summary>
    public void TakeHit(float damage, float stun, Vector3 knockVelocity)
    {
        hp -= damage;
        stunFrames = stun;
        Entity.PlayAnimation(hitClip, 0.03f, loop: false, restart: true);
        Entity.Character?.SetVelocity(knockVelocity);
    }

    public override void Update()
    {
        if (hp != shownHp)
        {
            shownHp = hp;
            ShowHp();
        }

        if (stunFrames > 0.0f)
        {
            stunFrames = Math.Max(0.0f, stunFrames - Time.FrameDelta);
            if (stunFrames <= 0.0f) { Entity.PlayAnimation(idleClip, 0.15f); }
        }
    }

    void ShowHp()
    {
        if (label.Length == 0) { return; }
        if (World.Find(label) is Entity target) { target.SetText($"HP {Math.Max(0.0f, hp):0}"); }
    }
}
