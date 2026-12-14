using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 回避。押すと、移動の入力の方（無ければ向いている方）へ決めたフレームだけ素早く動く。出始めは無敵。
/// </summary>
/// <remarks>
/// - 回避の間は歩き（CommandMove）と射撃（Shooter）を止める。向き（AimFacing）は変えられるが、動く向きは押したときのまま。
/// - 無敵は自分の Collider を切る（当たりが素通りする）。CharacterBody は自分の enabled を見ないので、床も壁も抜けない。
/// - CommandMove と Collider の enabled はこの部品が持つ（Start で必ず true に戻す）。
/// - シーンでは AimFacing の後・Shooter の前に並べる（向いてから出る・押した更新から撃たない）。
/// </remarks>
public sealed class Dodge : Behaviour
{
    public string dodgeAction = "Dodge";
    public string moveAction = "Move";
    /// <summary>1秒に進む距離</summary>
    public float speed = 22.0f;
    /// <summary>回避の長さ（フレーム）</summary>
    public float durationFrames = 18.0f;
    /// <summary>押してから無敵の長さ（フレーム）。0 なら無敵なし</summary>
    public float invincibleFrames = 12.0f;
    /// <summary>終わってから、次を出せるまで（フレーム）</summary>
    public float cooldownFrames = 24.0f;
    /// <summary>移動の入力がこれより短ければ「入力が無い」</summary>
    public float deadZone = 0.3f;
    /// <summary>出したときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string sound = "";
    /// <summary>回避が終わったら音を止めるか（長い噴射の音を回避の長さだけ鳴らす）</summary>
    public bool stopSoundAtEnd = true;

    /// <summary>小数の端数で1回遅れないための許し（フレーム）</summary>
    const float Epsilon = 1e-3f;

    /// <summary>回避を始めてからのフレーム。していなければ負</summary>
    float elapsed = -1.0f;
    float cooldown;
    Vector3 direction;
    bool invincible;
    /// <summary>鳴らしている回避の音（止めるため。0 なら無い）</summary>
    uint soundId;

    public bool IsDodging => elapsed >= 0.0f;
    /// <summary>回避がどこまで進んだか（0〜1）。していなければ 0</summary>
    public float Progress => IsDodging && durationFrames > 0.0f ? Math.Clamp(elapsed / durationFrames, 0.0f, 1.0f) : 0.0f;
    /// <summary>回避で動く向き（地面の上・長さ1）。IsDodging の間だけ意味がある</summary>
    public Vector3 Direction => direction;

    public override void Start()
    {
        if (Entity.Character is null) { Debug.LogError($"[Sandbox] Dodge: {Entity.Name} needs a CharacterBody"); }
        // 回避の途中でスクリプトが入れ替わると、保存される enabled だけが false のまま残る。必ず戻す
        SetWalking(true);
        SetCollider(true);
    }

    public override void Update()
    {
        if (IsDodging)
        {
            Advance();
            return;
        }
        if (cooldown > 0.0f) { cooldown -= Time.FrameDelta; }
        if (!Blocked && Input(dodgeAction).Pressed && cooldown <= Epsilon) { Begin(); }
    }

    /// <summary>true の間は回避を出せない（吹き飛ばされている間など。止める側が戻す）</summary>
    public bool Blocked { get; set; }

    /// <summary>回避の途中ならやめる（歩きと当たりを戻す。待ち時間は普通に終わったときと同じ）</summary>
    public void Cancel()
    {
        if (IsDodging) { End(); }
    }

    void Begin()
    {
        Vector2 move = Input(moveAction).Axis;
        Vector3 wanted = move.LengthSquared() >= deadZone * deadZone ? CameraPlane.ToWorld(move) : Transform.Forward;
        wanted.Y = 0.0f;
        direction = Vector3.Normalize(wanted);
        // この更新は、もう CommandMove が歩きを頼んだ後。速さが足されないよう、動くのは次の更新から
        elapsed = 0.0f;

        SetWalking(false);
        if (Entity.GetComponent<Shooter>() is Shooter shooter) { shooter.Blocked = true; }
        if (invincibleFrames > 0.0f)
        {
            invincible = true;
            SetCollider(false);
        }
        if (sound.Length > 0) { soundId = Audio.Play(sound, Transform.Position); }
    }

    void Advance()
    {
        Entity.Character?.Move(direction * speed);
        elapsed += Time.FrameDelta;
        if (invincible && elapsed >= invincibleFrames - Epsilon) { EndInvincible(); }
        if (elapsed >= durationFrames - Epsilon) { End(); }
    }

    void End()
    {
        elapsed = -1.0f;
        cooldown = cooldownFrames;
        if (stopSoundAtEnd && soundId != 0) { Audio.Stop(soundId); }
        soundId = 0;
        if (invincible) { EndInvincible(); }
        SetWalking(true);
        if (Entity.GetComponent<Shooter>() is Shooter shooter) { shooter.Blocked = false; }
    }

    void EndInvincible()
    {
        invincible = false;
        SetCollider(true);
    }

    void SetWalking(bool enabled) => SetEnabled("CommandMove", enabled);
    void SetCollider(bool enabled) => SetEnabled("Collider", enabled);

    void SetEnabled(string component, bool enabled)
    {
        Entity.SetComponentJson(component, enabled ? "{\"enabled\":true}" : "{\"enabled\":false}");
    }
}
