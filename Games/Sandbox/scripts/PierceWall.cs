using EwanEngine;

namespace Sandbox;

/// <summary>
/// 弾が跳ねると貫通になる壁の印（中身は無い）。弾（Shot）は、これを持つ壁で跳ねると、消えるまで敵と盾（Shield）をすり抜ける。
/// </summary>
/// <remarks>
/// 決めるのは Shot の側。プレハブ resources/prefabs/FallingPierceWall.json の根に付けてある（跳ね返すのは Collider の layer "wall" で、ふつうの壁と同じ）。
/// </remarks>
public sealed class PierceWall : Behaviour
{
}
