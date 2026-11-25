using EwanEngine;

namespace Sandbox;

/// <summary>
/// 敵の体力。当てた側（Shot）が <see cref="TakeDamage"/> を呼ぶ。体力が 0 になると消え、EnemyRespawner に復活を頼む。
/// </summary>
public sealed class Enemy : Behaviour
{
    public int hp = 3;
    /// <summary>消えてから復活するまでの秒。0 なら復活しない</summary>
    public float respawnSeconds = 1.0f;
    /// <summary>復活で出すプレハブ（自分の元になった物）</summary>
    public string prefab = "Enemy";

    public void TakeDamage(int damage)
    {
        // 1回の更新に2発当たっても、消えるのは1回（消す予約は更新の最後に効く）
        if (hp <= 0) { return; }
        hp -= damage;
        if (hp > 0) { return; }

        if (respawnSeconds > 0.0f) { RequestRespawn(); }
        Entity.Destroy();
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
