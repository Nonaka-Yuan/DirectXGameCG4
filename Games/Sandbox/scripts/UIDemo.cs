using EwanEngine;

namespace Sandbox;

/// <summary>
/// UI の見本（シーン ui_demo）。メニューのパネルに付けておくと、中のボタンが押されたことを全部受け取れる
/// （OnUIAction は、押したボタンと、その親・祖先の全部に届く）。
/// HP をボタンで増やし減らしして、ゲージの塗り（SetFill）と文字（SetText）に出す。
/// </summary>
public sealed class UIDemo : Behaviour
{
    public int hp = 100;
    public int maxHp = 100;
    /// <summary>「ダメージ」1回で減る量</summary>
    public int damage = 20;
    /// <summary>「回復」1回で増える量</summary>
    public int heal = 15;
    /// <summary>MP は時間で溜まる（毎秒この割合）</summary>
    public float mpPerSecond = 0.2f;

    float mp;
    int shownHp = -1;
    float shownMp = -1.0f;

    public override void OnUIAction(string action, Entity source)
    {
        switch (action)
        {
            case "damage": hp = Math.Max(0, hp - damage); break;
            case "heal": hp = Math.Min(maxHp, hp + heal); break;
            case "spell":
                // MP が溜まっていれば使う
                if (mp >= 1.0f) { mp = 0.0f; hp = maxHp; }
                break;
        }
        Entity? message = World.Find("Message");
        message?.SetText($"「{source.Name}」を押した（action: {action}）");
        // 文字が変わったことを、少し跳ねて知らせる（resources/ui/motions/bump.uimotion.json。見た目だけ）
        message?.PlayUIMotion("bump");
    }

    public override void Update()
    {
        mp = Math.Min(1.0f, mp + mpPerSecond * Time.DeltaTime);

        // 変わったときだけ書き換える（毎フレーム JSON を作らないように）
        if (hp != shownHp)
        {
            shownHp = hp;
            World.Find("HpFill")?.SetFill((float)hp / maxHp);
            World.Find("HpText")?.SetText($"HP {hp} / {maxHp}");
        }
        // MP の塗りは 0.01 ずつ変わったら書く
        if (Math.Abs(mp - shownMp) >= 0.01f || (mp >= 1.0f && shownMp < 1.0f))
        {
            shownMp = mp;
            World.Find("MpFill")?.SetFill(mp);
        }
    }
}
