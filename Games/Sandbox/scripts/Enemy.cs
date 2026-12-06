using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 敵の体力。当てた側（Shot）が <see cref="TakeDamage"/> を呼ぶ。体力が 0 になると消え、EnemyRespawner に復活を頼む。
/// 頭の上に体力を出し（hpLabel）、体力が減るたびに減った量を浮かべる（damageText）。
/// </summary>
public sealed class Enemy : Behaviour
{
    public int hp = 30;
    /// <summary>消えてから復活するまでの秒。0 なら復活しない</summary>
    public float respawnSeconds = 1.0f;
    /// <summary>復活で出すプレハブ（自分の元になった物）</summary>
    public string prefab = "Enemy";

    /// <summary>減った量を浮かべる文字のプレハブ（PopupText）。空なら出さない</summary>
    public string damageText = "DamageText";
    /// <summary>減った量を出す高さ（自分の中心から上へ m）</summary>
    public float damageTextHeight = 0.7f;
    /// <summary>減った量の文字を、そこからどれだけずらすか（基準 1920x1080 の画素。右・下が正）。体力の文字の上に出す</summary>
    public Vector2 damageTextOffset = new(0.0f, -40.0f);
    /// <summary>頭の上に体力を出す UI のプレハブ（UIRect の worldFollow で自分に付いていく）。空なら出さない</summary>
    public string hpLabel = "HpLabel";
    /// <summary>体力を出す高さ（自分の中心から上へ m）</summary>
    public float hpLabelHeight = 0.7f;

    /// <summary>出した体力の UI の名前（入れ替えでも同じ物を使う。保存する）</summary>
    [SerializeField] string hpLabelName = "";
    Entity? label;
    /// <summary>体力の UI に書いてある値（変わったときだけ書き換える）</summary>
    int shownHp = -1;

    public override void Update()
    {
        if (hpLabel.Length == 0) { return; }
        if (label is not Entity l || !l.IsAlive)
        {
            label = (hpLabelName.Length > 0 ? World.Find(hpLabelName) : null) ?? SpawnLabel();
            shownHp = -1;
            if (label is null) { return; }
        }
        if (shownHp != hp)
        {
            label.Value.SetText(hp.ToString());
            shownHp = hp;
        }
    }

    Entity? SpawnLabel()
    {
        if (World.Instantiate(hpLabel) is not Entity spawned)
        {
            Debug.LogError($"[Sandbox] Enemy: prefab \"{hpLabel}\" was not found");
            hpLabel = "";
            return null;
        }
        spawned.SetComponentJson("UIRect", FormattableString.Invariant(
            $"{{\"worldAnchor\":true,\"worldFollow\":\"{Entity.Name}\",\"worldPoint\":[0,{hpLabelHeight},0]}}"));
        hpLabelName = spawned.Name;
        return spawned;
    }

    public void TakeDamage(int damage)
    {
        // 1回の更新に2発当たっても、消えるのは1回（消す予約は更新の最後に効く）
        if (hp <= 0) { return; }
        hp -= damage;
        PopupText.Spawn(World, damageText, Transform.Position + new Vector3(0.0f, damageTextHeight, 0.0f), damage.ToString(), damageTextOffset);
        if (hp > 0) { return; }

        if (respawnSeconds > 0.0f) { RequestRespawn(); }
        if (hpLabelName.Length > 0 && World.Find(hpLabelName) is Entity shown) { shown.Destroy(); }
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
