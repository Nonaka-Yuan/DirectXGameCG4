using EwanEngine;

namespace Sandbox;

/// <summary>
/// "Fire" を押すと、向いている前にプレハブ（既定は Shot）を出す。automatic なら、押している間撃ち続ける。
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
    /// <summary>true: 押している間、cooldownFrames ごとに撃ち続ける。false: 押した瞬間に1発</summary>
    public bool automatic = false;
    /// <summary>撃ったときに鳴らす音（resources/sounds/）。空なら鳴らさない</summary>
    public string fireSound = "shot";

    /// <summary>ほかの部品（回避など）が撃つのを止めている。プロパティなので保存されない（入れ替えで自然に戻る）</summary>
    public bool Blocked { get; set; }

    /// <summary>小数の引き算の端数で、撃つのが1回遅れないための許し（フレーム）</summary>
    const float Epsilon = 1e-3f;

    float cooldown;

    public override void Update()
    {
        cooldown -= Time.FrameDelta;

        InputAction fire = Input(fireAction);
        bool wantsFire = !Blocked && (automatic ? fire.Down : fire.Pressed);
        bool ready = cooldown <= Epsilon;
        if(!wantsFire || !ready)
        {
            // 撃たずに過ぎた分は貯めない（次に押したとき、続けて2発出ないように）
            if (ready) { cooldown = 0.0f; }
            return;
        }

        Transform t = Transform;
        if (fireSound.Length > 0) { Audio.Play(fireSound, t.Position); }
        if (World.Instantiate(prefab, t.Position + t.Forward * muzzle, t.Rotation) is null)
        {
            Debug.LogError($"[Sandbox] Shooter: prefab \"{prefab}\" was not found");
            return;
        }
        cooldown += cooldownFrames;
    }
}
