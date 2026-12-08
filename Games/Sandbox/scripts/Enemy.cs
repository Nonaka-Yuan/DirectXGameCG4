using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 敵の体力。当てた側（Shot）が <see cref="TakeDamage"/> を呼ぶ。体力が 0 になると消え、EnemyRespawner に復活を頼む。
/// destroyOnDeath が false なら倒れても消えない（ボス。倒れた後の振る舞いは、同じエンティティの Behaviour が <see cref="IsDead"/> を見て決める）。
/// 頭の上に体力のゲージを出し（hpGauge。動かすのは HpGauge）、体力が減るたびに減った量を浮かべる（damageText）。
/// </summary>
public sealed class Enemy : Behaviour, IHitPoints
{
    public int hp = 30;
    /// <summary>満タンの体力（ゲージの長さの元）。0 なら最初の更新の hp</summary>
    public int maxHp = 0;
    /// <summary>消えてから復活するまでの秒。0 なら復活しない</summary>
    public float respawnSeconds = 1.0f;
    /// <summary>復活で出すプレハブ（自分の元になった物）</summary>
    public string prefab = "Enemy";
    /// <summary>体力が 0 になったら消すか。false なら残す（ゲージだけ消す）</summary>
    public bool destroyOnDeath = true;
    /// <summary>体力が 0 になったときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string deathSound = "explosion";

    /// <summary>体力が 0 になったか</summary>
    public bool IsDead => hp <= 0;
    public int Hp => hp;
    public int MaxHp => maxHp > 0 ? maxHp : hp;

    /// <summary>減った量を浮かべる文字のプレハブ（PopupText）。空なら出さない</summary>
    public string damageText = "DamageText";
    /// <summary>減った量を出す高さ（自分の中心から上へ m）</summary>
    public float damageTextHeight = 0.7f;
    /// <summary>減った量の文字を、そこからどれだけずらすか（基準 1920x1080 の画素。右・下が正）。ゲージの上に出す</summary>
    public Vector2 damageTextOffset = new(0.0f, -40.0f);
    /// <summary>頭の上に出す体力のゲージのプレハブ（UIRect の worldFollow で自分に付いていく）。空なら出さない</summary>
    public string hpGauge = "HpGauge";
    /// <summary>ゲージを出す高さ（自分の中心から上へ m）</summary>
    public float hpGaugeHeight = 0.7f;

    /// <summary>出したゲージの名前（入れ替えでも同じ物を使う。保存する）</summary>
    [SerializeField] string hpGaugeName = "";
    Entity? gauge;

    public override void Update()
    {
        if (maxHp <= 0) { maxHp = hp; }
        // 倒れた後（消さずに残す物）は、消したゲージを作り直さない
        if (hpGauge.Length == 0 || IsDead) { return; }
        if (gauge is not Entity g || !g.IsAlive)
        {
            gauge = (hpGaugeName.Length > 0 ? World.Find(hpGaugeName) : null) ?? SpawnGauge();
        }
    }

    Entity? SpawnGauge()
    {
        if (World.Instantiate(hpGauge) is not Entity spawned)
        {
            Debug.LogError($"[Sandbox] Enemy: prefab \"{hpGauge}\" was not found");
            hpGauge = "";
            return null;
        }
        spawned.SetComponentJson("UIRect", FormattableString.Invariant(
            $"{{\"worldAnchor\":true,\"worldFollow\":\"{Entity.Name}\",\"worldPoint\":[0,{hpGaugeHeight},0]}}"));
        hpGaugeName = spawned.Name;
        return spawned;
    }

    public void TakeDamage(int damage)
    {
        // 1回の更新に2発当たっても、消えるのは1回（消す予約は更新の最後に効く）
        if (hp <= 0) { return; }
        hp -= damage;
        PopupText.Spawn(World, damageText, Transform.Position + new Vector3(0.0f, damageTextHeight, 0.0f), damage.ToString(), damageTextOffset);
        if (hp > 0) { return; }

        if (deathSound.Length > 0) { Audio.Play(deathSound, Transform.Position); }
        if (respawnSeconds > 0.0f) { RequestRespawn(); }
        if (hpGaugeName.Length > 0 && World.Find(hpGaugeName) is Entity shown) { shown.Destroy(); }
        hpGaugeName = "";
        if (destroyOnDeath) { Entity.Destroy(); }
    }

    void RequestRespawn()
    {
        foreach (Entity entity in World.Query("EnemyRespawner"))
        {
            if (entity.GetComponent<EnemyRespawner>() is not EnemyRespawner respawner) { continue; }
            respawner.Schedule(prefab, Transform, respawnSeconds);
            return;
        }
        Debug.LogError($"[Sandbox] Enemy: {Entity.Name} cannot come back (no EnemyRespawner in the scene)");
    }
}
