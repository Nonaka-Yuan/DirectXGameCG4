using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 回避の間、見た目を動く方へ転がす。親の Dodge を読むだけで、Dodge はこの部品を知らない。
/// </summary>
/// <remarks>
/// - 見た目（MeshRenderer）を持つ子のエンティティに付ける。親（player）を回すと、狙う向き・当たり・カメラの見る点まで回ってしまうため。
/// - 見た目だけ。回り方はゲームの結果に効かない。
/// - 回す中心は親の中心（親から見た 0）。見た目の子を足元の位置に置いたモデル（restPosition）でも、親の中心のまわりに転がる。
/// </remarks>
public sealed class DodgeRoll : Behaviour
{
    /// <summary>回避1回で何回転するか</summary>
    public float turns = 1.0f;
    /// <summary>見た目の箱の半分の大きさ。角が床にめり込まないよう、この分だけ持ち上げる（0 なら持ち上げない）</summary>
    public Vector3 halfSize = new(0.5f, 0.5f, 0.5f);
    /// <summary>ふだんの位置（親から見た位置）。足元が原点のモデルを、親の中心より下へ置くとき</summary>
    public Vector3 restPosition = Vector3.Zero;
    /// <summary>見た目の箱の中心（自分から見た位置）。足元が原点のモデルなら、高さの半分</summary>
    public Vector3 boxCenter = Vector3.Zero;

    bool rolling;

    public override void Start() => Reset();

    public override void Update()
    {
        Entity? parent = Entity.Parent;
        if (parent?.GetComponent<Dodge>() is not Dodge dodge || !dodge.IsDodging)
        {
            if (rolling) { Reset(); }
            return;
        }
        rolling = true;

        // 動く向きへ前転する軸（上 × 動く向き）。回避中も狙って向きが変わるので、毎回、親から見た軸に直す
        Quaternion facing = parent.Value.Transform.Rotation;
        Vector3 axis = Vector3.Cross(Vector3.UnitY, dodge.Direction);
        Vector3 localAxis = Rotations.Rotate(Quaternion.Conjugate(facing), axis);

        Transform t = Transform;
        t.Rotation = Rotations.AxisAngle(localAxis, dodge.Progress * turns * MathF.Tau);
        // 親の中心のまわりに回す（ふだんの位置も一緒に回る）
        t.Position = Rotations.Rotate(t.Rotation, restPosition) + new Vector3(0.0f, Lift(t.Rotation), 0.0f);
        Transform = t;
    }

    /// <summary>回した箱のいちばん低い所が、回していないときと同じ高さになるように持ち上げる量（下がるときは 0）</summary>
    float Lift(Quaternion rotation)
    {
        // 箱の半分の高さ（回した向きでの）
        float extent = MathF.Abs(Rotations.Rotate(rotation, Vector3.UnitX).Y) * halfSize.X
            + MathF.Abs(Rotations.Rotate(rotation, Vector3.UnitY).Y) * halfSize.Y
            + MathF.Abs(Rotations.Rotate(rotation, Vector3.UnitZ).Y) * halfSize.Z;
        float restBottom = restPosition.Y + boxCenter.Y - halfSize.Y;
        float rolledBottom = Rotations.Rotate(rotation, restPosition + boxCenter).Y - extent;
        return MathF.Max(0.0f, restBottom - rolledBottom);
    }

    /// <summary>まっすぐに戻す（回避の途中でスクリプトが入れ替わっても、傾いたまま残らないように Start でも呼ぶ）</summary>
    void Reset()
    {
        rolling = false;
        Transform t = Transform;
        t.Rotation = Quaternion.Identity;
        t.Position = restPosition;
        Transform = t;
    }
}
