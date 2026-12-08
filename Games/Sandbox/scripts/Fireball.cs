using EwanEngine;

namespace Sandbox;

/// <summary>
/// ボスの火球。向いている前へまっすぐ飛び、プレイヤーに当たったら体力を減らして消える。壁（と床）に当たっても消える。跳ねない。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/Fireball.json に付けてあり、<see cref="BossGun"/> が出す。
/// 当たる相手は Collider の hits（player・wall）。回避の無敵の間はプレイヤーの Collider が切れているので、すり抜ける。
/// 当たった後の無敵（PlayerHealth）の間に当たったときは、減らないが火球は消える。
/// 床も wall の層なので、火球の下の端が床（y 0）に付かない高さで出す（BossGun の height）。
/// </remarks>
public sealed class Fireball : Behaviour
{
    /// <summary>1秒に進む距離（向いている前へ）</summary>
    public float speed = 8.0f;
    /// <summary>寿命（秒）</summary>
    public float lifeSeconds = 8.0f;
    /// <summary>プレイヤーの体力を減らす量</summary>
    public int damage = 20;
    /// <summary>消える所に出すエフェクト。空なら出さない</summary>
    public string hitEffect = "fireball_burst";
    /// <summary>消える所で鳴らす音。空なら鳴らさない</summary>
    public string hitSound = "hit";

    /// <summary>出てからの秒（保存する）</summary>
    [SerializeField] float age;

    public override void OnHitEnter(Hit hit)
    {
        if (hit.Other.GetComponent<PlayerHealth>() is PlayerHealth health)
        {
            health.TakeDamage(damage, Entity.Name);
        }
        Burst(hit.Point);
    }

    public override void Update()
    {
        age += Time.DeltaTime;
        if (age > lifeSeconds)
        {
            Entity.Destroy();
            return;
        }
        Transform t = Transform;
        t.Position += t.Forward * (speed * Time.DeltaTime);
        Transform = t;
    }

    void Burst(System.Numerics.Vector3 point)
    {
        if (hitEffect.Length > 0) { Effect.Play(hitEffect, point); }
        if (hitSound.Length > 0) { Audio.Play(hitSound, point); }
        Entity.Destroy();
    }
}
