using EwanEngine;

namespace Sandbox;

/// <summary>
/// 弾が当たると分かれる壁の印と、分け方。弾（Shot）は、これを持つ壁で跳ねたとき、跳ねた向きを真ん中に扇で分かれる。
/// </summary>
/// <remarks>
/// 分けるのは Shot の側（壁は数を持つだけ）。分かれた弾はもう分かれない。
/// プレハブ resources/prefabs/FallingSplitWall.json の根に付けてある（跳ね返すのは Collider の layer "wall" で、ふつうの壁と同じ）。
/// </remarks>
public sealed class SplitWall : Behaviour
{
    /// <summary>真ん中の1発の左右に、それぞれ何発足すか（1 なら全部で 3 発）</summary>
    public int perSide = 1;
    /// <summary>隣どうしの弾の向きの開き（度）</summary>
    public float spreadDegrees = 30.0f;
}
