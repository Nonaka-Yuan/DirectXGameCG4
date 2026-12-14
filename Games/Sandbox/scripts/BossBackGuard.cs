using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ボスの後ろへ回らせない（ボスに付ける）。相手（target）がボスの真ん中（位置の x）より左へ行ったら、ボスの頭の前まで右へ吹き飛ばす。ダメージは無い。
/// </summary>
/// <remarks>
/// - 飛ばすのは相手の <see cref="Knockback"/>（無ければ何もしない）。knockbackSeconds で、頭（当たりの箱の右端）＋ frontMargin に着くように速さを決める。
///   飛ばしている間もボスは進むので、その分（Boss の speedPerSecond × 秒）も足す。
/// - ボスの横（当たりの箱の z の幅）の中に居ると、まっすぐ右へ飛ばすとボスの背中にぶつかる。そのときは先に近いほうの横（箱の外へ laneMargin）へ z だけ飛ばし、
///   次の更新でまだ左に居れば、改めて右へ飛ばす（2回に分ける）。
/// - 右へ飛ばした後 retrySeconds は飛ばさない。壁に止められて左に残ったとき、続けて飛ばして歩けないままにしないため（その間に自分で出られる）。
/// - ボスが倒れたら何もしない。相手が飛ばされている最中も何もしない。
/// </remarks>
public sealed class BossBackGuard : Behaviour
{
    /// <summary>見張る相手の名前</summary>
    public string target = "player";
    /// <summary>右へ飛ばすのにかける秒</summary>
    public float knockbackSeconds = 0.4f;
    /// <summary>横へよけさせるのにかける秒（ボスの真後ろに居たとき）</summary>
    public float sidestepSeconds = 0.15f;
    /// <summary>着く所: ボスの頭から、さらに右へ何 m か（相手の中心の位置）</summary>
    public float frontMargin = 1.5f;
    /// <summary>横へよけさせるとき、当たりの箱の横からどれだけ離すか（m。相手の幅の半分より少し大きく）</summary>
    public float laneMargin = 0.6f;
    /// <summary>この z の幅の中は「ボスの真後ろ」とみなす（箱の横から外へ m。相手の幅の半分）</summary>
    public float targetHalfWidth = 0.5f;
    /// <summary>右へ飛ばし終わってから、次に飛ばせるまでの秒</summary>
    public float retrySeconds = 0.5f;
    /// <summary>飛ばしたときのカメラの揺れ（強さ 0〜1）。0 なら揺らさない</summary>
    public float shake = 0.2f;

    /// <summary>次に飛ばせるまでの残りの秒（保存する）</summary>
    [SerializeField] float wait;

    public override void Update()
    {
        if (wait > 0.0f) { wait -= Time.DeltaTime; }
        if (Entity.GetComponent<Enemy>() is Enemy enemy && enemy.IsDead) { return; }
        if (World.Find(target) is not Entity player || player.GetComponent<Knockback>() is not Knockback knockback) { return; }
        if (wait > 0.0f || knockback.IsActive || player.GetComponent<PlayerHealth>()?.IsDead == true) { return; }
        Vector3 p = player.Transform.Position;
        if (p.X >= Transform.Position.X) { return; }
        if (ColliderBox.World(Entity) is not (Vector3 min, Vector3 max)) { return; }

        // --- ボスの真後ろ（z の幅の中）: 先に近いほうの横へよける ---
        if (p.Z > min.Z - targetHalfWidth && p.Z < max.Z + targetHalfWidth)
        {
            float middle = (min.Z + max.Z) * 0.5f;
            float laneZ = p.Z >= middle ? max.Z + laneMargin : min.Z - laneMargin;
            knockback.Push(new Vector3(0.0f, 0.0f, (laneZ - p.Z) / sidestepSeconds), sidestepSeconds, Entity.Name);
            return;
        }

        // --- 横に居る: 頭の前まで右へ ---
        float speed = Entity.GetComponent<Boss>() is Boss boss ? boss.speedPerSecond : 0.0f;
        float goalX = max.X + frontMargin + speed * knockbackSeconds;
        knockback.Push(new Vector3((goalX - p.X) / knockbackSeconds, 0.0f, 0.0f), knockbackSeconds, Entity.Name);
        wait = knockbackSeconds + retrySeconds;
        if (shake > 0.0f) { Camera.Shake(shake, 0.2f); }
    }
}
