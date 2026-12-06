using EwanEngine;

namespace Sandbox;

/// <summary>
/// 盾の印（中身は無い）。盾は壁と同じ layer "wall" で弾を跳ね返すが、貫通の弾（Shot）はこれを持つ物をすり抜ける。
/// </summary>
/// <remarks>プレハブ resources/prefabs/ShieldEnemy.json の子の Shield に付けてある。</remarks>
public sealed class Shield : Behaviour
{
}
