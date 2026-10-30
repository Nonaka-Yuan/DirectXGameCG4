using EwanEngine;

namespace Sandbox;

/// <summary>
/// まっすぐ飛ぶ弾。何かに当たるか、寿命が尽きたら消える。当たった相手が Collectible なら一緒に消す。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/Shot.json に付けてあり、Shooter が World.Instantiate で出す。
/// 当たる相手は Collider の hits（Coin・Wall・Crate）で決まる。弾は速いので Collider は sweep。
/// </remarks>
public sealed class Shot : Behaviour
{
    /// <summary>1フレームに進む距離（向いている前へ）</summary>
    public float speed = 0.6f;
    public int lifeFrames = 90;

    int age;

    public override void OnHitEnter(Hit hit)
    {
        if (hit.Other.Has("Collectible"))
        {
            Debug.Log($"[Sandbox] {Entity.Name} collected {hit.Other.Name}");
            hit.Other.Destroy();
        }
        Entity.Destroy();
    }

    public override void Update()
    {
        if (++age > lifeFrames)
        {
            Entity.Destroy();
            return;
        }
        Transform t = Transform;
        t.Position += t.Forward * speed;
        Transform = t;
    }
}
