using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ボス。左から右（ワールドの +x）へ一定の速さで進み続ける。当たりは solid なので、追いつくとプレイヤーを押す。
/// 体力は同じエンティティの <see cref="Enemy"/>（destroyOnDeath を false にして、倒れても消さない）。
/// 倒れたら動きを止め、defeatClip を1回流してその姿勢で止まり、当たりを切る（弾は抜ける）。
/// </summary>
public sealed class Boss : Behaviour
{
    /// <summary>右へ進む速さ（m/秒）。プレイヤー（6.3）より遅いので、進み続ければ離せる</summary>
    public float speedPerSecond = 2.5f;
    /// <summary>進んでいる間に流すクリップ（ループ）</summary>
    public string moveClip = "Swim";
    /// <summary>倒れたら1回だけ流すクリップ（最後の姿勢で止まる）</summary>
    public string defeatClip = "Defeat";

    /// <summary>倒れた後の処理を済ませたか（入れ替えでもやり直さない。保存する）</summary>
    [SerializeField] bool defeated = false;
    /// <summary>進むクリップを流し始めたか（入れ替えで忘れても、同じクリップを流し直すだけで頭には戻らない）</summary>
    bool moving;

    public override void Update()
    {
        if (defeated) { return; }
        if (Entity.GetComponent<Enemy>() is not Enemy enemy)
        {
            Debug.LogError($"[Sandbox] Boss: {Entity.Name} has no Enemy (the hp lives there)");
            defeated = true;
            return;
        }
        if (enemy.IsDead)
        {
            Defeat();
            return;
        }

        if (!moving && moveClip.Length > 0)
        {
            Entity.PlayAnimation(moveClip);
            moving = true;
        }
        Transform t = Transform;
        t.Position += new Vector3(speedPerSecond * Time.DeltaTime, 0.0f, 0.0f);
        Transform = t;
    }

    void Defeat()
    {
        defeated = true;
        if (defeatClip.Length > 0) { Entity.PlayAnimation(defeatClip, 0.2f, loop: false, restart: true); }
        Entity.SetComponentJson("Collider", "{\"enabled\":false}");
    }
}
