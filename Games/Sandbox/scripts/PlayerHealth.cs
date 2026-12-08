using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// プレイヤーの体力。当てた側（ボスの火球 <see cref="Fireball"/>・雑魚の <see cref="ContactDamage"/>）が <see cref="TakeDamage"/> を呼ぶ。
/// 当たったら invincibleSeconds の間は無敵（見た目の子が点滅する）。0 になったらゲームオーバー: 文字（gameOverLabel）を出し、操作を止める。
/// </summary>
/// <remarks>
/// 回避（Dodge）の無敵は Collider を切るので、そもそも当たりが来ない。ここの無敵は「当たった後」の分だけ。
/// 体力のゲージは <see cref="HpGauge"/>（target にこのエンティティの名前を書く）。<see cref="IHitPoints"/> で読む。
/// </remarks>
public sealed class PlayerHealth : Behaviour, IHitPoints
{
    public int hp = 100;
    /// <summary>満タンの体力（ゲージの長さの元）。0 なら最初の更新の hp</summary>
    public int maxHp = 0;
    /// <summary>当たった後の無敵の秒（この間は当たっても減らない）</summary>
    public float invincibleSeconds = 1.0f;
    /// <summary>無敵の間の点滅の間隔（秒。消えている・見えているを、この秒ごとに入れ替える）。0 なら点滅しない</summary>
    public float blinkSeconds = 0.08f;
    /// <summary>点滅させる見た目の子の名前（大きさを 0 にして消す）。空なら点滅しない</summary>
    public string modelName = "PlayerModel";
    /// <summary>体力が 0 になったら出す UI（ふだんは隠しておく）</summary>
    public string gameOverLabel = "UIGameOver";
    /// <summary>減った量を浮かべる文字のプレハブ（PopupText）。空なら出さない</summary>
    public string damageText = "DamageText";
    /// <summary>減った量を出す高さ（自分の中心から上へ m）</summary>
    public float damageTextHeight = 1.2f;
    /// <summary>減った量の文字の色</summary>
    public Vector4 damageTextColor = new(1.0f, 0.35f, 0.3f, 1.0f);
    /// <summary>当たったときのカメラの揺れ（強さ 0〜1）。0 なら揺らさない</summary>
    public float hitShake = 0.4f;
    /// <summary>当たったときの音（resources/sounds/）。空なら鳴らさない</summary>
    public string hurtSound = "damaged";
    /// <summary>体力が 0 になったときの音。空なら鳴らさない</summary>
    public string downSound = "down";

    /// <summary>無敵の残りの秒（入れ替えでも続ける。保存する）</summary>
    [SerializeField] float invincibleLeft;
    /// <summary>ゲームオーバーの処理を済ませたか（保存する）</summary>
    [SerializeField] bool gameOver;
    /// <summary>見た目の子を今見せているか（変わったときだけ書くため）。最初の更新で必ず書く</summary>
    bool? shownVisible;
    Vector3 modelScale = Vector3.One;

    public int Hp => hp;
    public int MaxHp => maxHp > 0 ? maxHp : hp;
    /// <summary>体力が 0 になったか</summary>
    public bool IsDead => hp <= 0;
    /// <summary>当たった後の無敵の間か</summary>
    public bool IsInvincible => invincibleLeft > 0.0f;

    public override void Update()
    {
        if (maxHp <= 0) { maxHp = hp; }
        if (invincibleLeft > 0.0f) { invincibleLeft = System.Math.Max(0.0f, invincibleLeft - Time.DeltaTime); }
        if (IsDead && !gameOver) { GameOver(); }
        ShowBlink();
    }

    /// <summary>
    /// 体力を減らす。無敵の間・もう 0 のときは何もしない（false）。from は当てた物の名前（ログ用）。
    /// </summary>
    public bool TakeDamage(int damage, string from)
    {
        if (damage <= 0 || IsDead || IsInvincible) { return false; }
        hp = System.Math.Max(0, hp - damage);
        invincibleLeft = invincibleSeconds;
        Debug.Log($"[Sandbox] PlayerHealth: {Entity.Name} took {damage} from {from} (hp {hp})");
        PopupText.Spawn(World, damageText, Transform.Position + new Vector3(0.0f, damageTextHeight, 0.0f), damage.ToString(), Vector2.Zero, damageTextColor);
        if (hitShake > 0.0f) { Camera.Shake(hitShake, 0.3f); }
        if (hurtSound.Length > 0 && !IsDead) { Audio.Play(hurtSound, Transform.Position); }
        if (IsDead) { GameOver(); }
        return true;
    }

    /// <summary>ゲームオーバー: 文字を出し、操作（PlayerInput）と歩き（CommandMove）を止める。1回だけ</summary>
    void GameOver()
    {
        if (gameOver) { return; }
        gameOver = true;
        invincibleLeft = 0.0f;
        if (downSound.Length > 0) { Audio.Play(downSound, Transform.Position); }
        Debug.Log($"[Sandbox] PlayerHealth: {Entity.Name} is down (game over)");
        if (gameOverLabel.Length > 0)
        {
            if (World.Find(gameOverLabel) is Entity label) { label.ShowUI(); }
            else { Debug.LogError($"[Sandbox] PlayerHealth: UI \"{gameOverLabel}\" was not found"); }
        }
        Entity.SetComponentJson("PlayerInput", "{\"enabled\":false}");
        Entity.SetComponentJson("CommandMove", "{\"enabled\":false}");
    }

    /// <summary>無敵の間は見た目の子を点滅させる（見た目だけ。当たりには効かない）</summary>
    void ShowBlink()
    {
        if (modelName.Length == 0 || blinkSeconds <= 0.0f) { return; }
        // 残りの秒を間隔で割った数の偶奇で入れ替える（同じ残りなら同じ見え方）
        bool visible = invincibleLeft <= 0.0f || ((int)(invincibleLeft / blinkSeconds) % 2) == 0;
        if (visible == shownVisible) { return; }
        if (Entity.FindChild(modelName) is not Entity model) { return; }
        Transform t = model.Transform;
        if (shownVisible is null && t.Scale != Vector3.Zero) { modelScale = t.Scale; }
        t.Scale = visible ? modelScale : Vector3.Zero;
        model.Transform = t;
        shownVisible = visible;
    }
}
