using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>2軸の入力（x が右・y が画面の奥）を、使っているカメラから見た地面の向きに直す。CommandMove と同じ決まり</summary>
public static class CameraPlane
{
    /// <summary>地面の向き（Y は 0）。長さは入力のまま</summary>
    public static Vector3 ToWorld(Vector2 axis)
    {
        // カメラの前を地面に落とす（真下を向いたカメラなら世界の奥 +Z）
        Vector3 f = Camera.Forward;
        Vector2 forward = new(f.X, f.Z);
        forward = forward.LengthSquared() > 1e-6f ? Vector2.Normalize(forward) : Vector2.UnitY;
        // 左手系（+X が右・+Y が上・+Z が奥）では、前 (x, z) の右は (z, -x)
        Vector2 right = new(forward.Y, -forward.X);
        Vector2 d = right * axis.X + forward * axis.Y;
        return new Vector3(d.X, 0.0f, d.Y);
    }
}
