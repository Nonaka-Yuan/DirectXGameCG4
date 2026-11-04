using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Fire" を押すと、向いている前にプレハブ（既定は Shot）を出す。
/// </summary>
/// <remarks>出す物はプレハブの名前で選ぶ（C# は「何を出すか」を知らない。中身は JSON）</remarks>
public sealed class Shooter : Behaviour
{
    public string fireAction = "Fire";
    public string prefab = "Shot";
    /// <summary>自分の中心から前へ、どれだけ離して出すか</summary>
    public float muzzle = 0.8f;
    /// <summary>次を撃てるまでのフレーム数（1フレーム ＝ 1/60 秒のゲームの時間。格闘の硬直と同じ数え方）</summary>
    public float cooldownFrames = 8.0f;
    /// <summary>撃ったときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string fireSound = "shot";

    float cooldown;

    public override void Update()
    {
        if (cooldown > 0.0f) { cooldown -= Time.FrameDelta; }
        if (!Input(fireAction).Pressed || cooldown > 0.0f) { return; }

        Transform t = Transform;
        if (fireSound.Length > 0) { Audio.Play(fireSound, t.Position); }
        if (World.Instantiate(prefab, t.Position + t.Forward * muzzle, t.Rotation) is null)
        {
            Debug.LogError($"[Sandbox] Shooter: prefab \"{prefab}\" was not found");
            return;
        }
        cooldown = cooldownFrames;
    }
}
