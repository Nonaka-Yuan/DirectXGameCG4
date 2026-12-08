using EwanEngine;

namespace Sandbox;

/// <summary>
/// 触れたプレイヤーの体力を減らす（雑魚の体当たり）。触れている間は、プレイヤーの無敵が切れるたびにまた減らす。
/// </summary>
/// <remarks>
/// 自分の Collider の hits に相手の層（player）を書いておく（当たりを知るのは hits に書いた側だけ）。
/// 回避の無敵の間はプレイヤーの Collider が切れているので、触れない。
/// </remarks>
public sealed class ContactDamage : Behaviour
{
    /// <summary>減らす量</summary>
    public int damage = 10;

    public override void OnHitEnter(Hit hit) => Touch(hit);
    public override void OnHitStay(Hit hit) => Touch(hit);

    void Touch(Hit hit)
    {
        hit.Other.GetComponent<PlayerHealth>()?.TakeDamage(damage, Entity.Name);
    }
}
