namespace Sandbox;

/// <summary>
/// 体力を持つ物（敵の <see cref="Enemy"/>・プレイヤーの <see cref="PlayerHealth"/>）。ゲージ（<see cref="HpGauge"/>）はこれだけを読む。
/// </summary>
public interface IHitPoints
{
    /// <summary>今の体力</summary>
    int Hp { get; }
    /// <summary>満タンの体力（ゲージの長さの元）</summary>
    int MaxHp { get; }
}
