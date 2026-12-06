using EwanEngine;

namespace Sandbox;

/// <summary>
/// 頭の上の体力のゲージ。付いていく敵（UIRect の worldFollow）の <see cref="Enemy"/> の残りを、子の塗り（fillName）に出す。
/// 減った所は白い帯（delayName）がしばらく残り、遅れて縮む（どれだけ削ったかが見える）。
/// </summary>
/// <remarks>
/// プレハブ resources/prefabs/HpGauge.json の根に付けてある（Enemy が出す）。相手が居なくなったら消すのは FollowLabel。
/// 塗りは Image の fill を SetFill で書く（変わったときだけ）。白い帯は塗りの後ろ（UIRect の order が小さい）。
/// </remarks>
public sealed class HpGauge : Behaviour
{
    /// <summary>残りを出す子の名前</summary>
    public string fillName = "HpGaugeFill";
    /// <summary>減った所を白く残す子の名前</summary>
    public string delayName = "HpGaugeDelay";
    /// <summary>減ってから白い帯が縮み始めるまでの秒（続けて当たると、そのたびに待ち直す）</summary>
    public float delayHoldSeconds = 0.4f;
    /// <summary>白い帯の縮む速さ（ゲージの全部の長さを 1 として毎秒）</summary>
    public float delayShrinkPerSecond = 1.5f;

    /// <summary>付いていく相手の名前（最初の更新で UIRect から読む）</summary>
    string? target;
    /// <summary>塗りに出している割合（入れ替えでも続けるので保存する）</summary>
    [SerializeField] float shownFill = 1.0f;
    /// <summary>白い帯に出している割合</summary>
    [SerializeField] float shownDelay = 1.0f;
    /// <summary>白い帯が縮み始めるまでの残りの秒</summary>
    [SerializeField] float holdLeft;
    Entity? fill;
    Entity? delay;

    public override void Update()
    {
        if (target is null)
        {
            string? json = Entity.GetComponentJson("UIRect");
            target = json is null ? "" : System.Text.Json.Nodes.JsonNode.Parse(json)?["worldFollow"]?.GetValue<string>() ?? "";
        }
        if (target.Length == 0 || World.Find(target)?.GetComponent<Enemy>() is not Enemy enemy) { return; }

        fill ??= Entity.FindChild(fillName);
        delay ??= Entity.FindChild(delayName);
        float ratio = enemy.maxHp > 0 ? System.Math.Clamp((float)enemy.hp / enemy.maxHp, 0.0f, 1.0f) : 1.0f;

        // --- 残り: すぐ合わせる ---
        if (ratio != shownFill)
        {
            if (ratio < shownFill) { holdLeft = delayHoldSeconds; }
            shownFill = ratio;
            fill?.SetFill(shownFill);
        }

        // --- 減った所: 待ってから追いかけて縮む（増えたときは白い帯を出さない） ---
        float next = shownDelay;
        if (next < shownFill) { next = shownFill; }
        else if (next > shownFill)
        {
            if (holdLeft > 0.0f) { holdLeft -= Time.DeltaTime; }
            else { next = System.Math.Max(shownFill, next - delayShrinkPerSecond * Time.DeltaTime); }
        }
        if (next != shownDelay)
        {
            shownDelay = next;
            delay?.SetFill(shownDelay);
        }
    }
}
