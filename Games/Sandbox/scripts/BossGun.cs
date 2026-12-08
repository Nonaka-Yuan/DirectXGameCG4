using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// ボスが火球を撃つ。intervalSeconds ごとに1発、撃った瞬間のプレイヤー（target）の場所へ向けて、頭の先から出す。
/// 同じエンティティの <see cref="Enemy"/> が倒れたら撃たない。
/// </summary>
/// <remarks>
/// 頭の先は Collider の箱のいちばん前（ワールドの +x。StageTimeline のセットを置く基準と同じ）。
/// 狙いは水平だけ（高さは height のまま）。火球は向いている前へ飛ぶ（<see cref="Fireball"/>）。
/// </remarks>
public sealed class BossGun : Behaviour
{
    /// <summary>撃つ間隔（秒）</summary>
    public float intervalSeconds = 3.0f;
    /// <summary>最初の1発までの秒</summary>
    public float firstSeconds = 3.0f;
    /// <summary>出す弾のプレハブ</summary>
    public string prefab = "Fireball";
    /// <summary>狙う相手の名前</summary>
    public string target = "player";
    /// <summary>弾を出す高さ（ワールドの y）。火球の下の端が床（y 0）に付かない高さにする（半径 1.2 なら 1.3）</summary>
    public float height = 1.3f;
    /// <summary>頭の先から、さらに前へ出す距離（m）</summary>
    public float muzzle = 0.5f;
    /// <summary>撃つときに鳴らす音。空なら鳴らさない</summary>
    public string fireSound = "shot";

    /// <summary>次に撃つまでの秒（保存する）</summary>
    [SerializeField] float wait = -1.0f;

    public override void Update()
    {
        if (wait < 0.0f) { wait = firstSeconds; }
        if (Entity.GetComponent<Enemy>() is Enemy enemy && enemy.IsDead) { return; }
        wait -= Time.DeltaTime;
        if (wait > 0.0f) { return; }
        wait += intervalSeconds;
        Fire();
    }

    void Fire()
    {
        if (World.Find(target) is not Entity player) { return; }
        if (player.GetComponent<PlayerHealth>() is PlayerHealth health && health.IsDead) { return; }

        Vector3 head = new(Front(), height, Transform.Position.Z);
        Vector3 to = player.Transform.Position - head;
        to.Y = 0.0f;
        if (to.LengthSquared() < 1e-6f) { to = Vector3.UnitX; }
        to = Vector3.Normalize(to);
        Vector3 start = head + to * muzzle;
        Quaternion rotation = Rotations.AxisAngle(Vector3.UnitY, MathF.Atan2(to.X, to.Z));
        if (World.Instantiate(prefab, start, rotation) is not Entity shot)
        {
            Debug.LogError($"[Sandbox] BossGun: prefab \"{prefab}\" was not found");
            prefab = "";
            return;
        }
        if (fireSound.Length > 0) { Audio.Play(fireSound, start); }
        Debug.Log($"[Sandbox] BossGun: {Entity.Name} fired {shot.Name} at {player.Name}");
    }

    /// <summary>当たりの箱のいちばん前（ワールドの x）。箱が無ければ自分の位置</summary>
    float Front()
    {
        string? json = Entity.GetComponentJson("Collider");
        var node = json is null ? null : System.Text.Json.Nodes.JsonNode.Parse(json);
        if (node?["size"] is not System.Text.Json.Nodes.JsonArray s || s.Count < 3) { return Transform.Position.X; }
        Vector3 center = Vec(node["center"]);
        Vector3 half = new(s[0]!.GetValue<float>() * 0.5f, s[1]!.GetValue<float>() * 0.5f, s[2]!.GetValue<float>() * 0.5f);
        Transform t = Transform;
        float front = float.MinValue;
        for (int i = 0; i < 8; ++i)
        {
            Vector3 corner = center + new Vector3((i & 1) != 0 ? half.X : -half.X, (i & 2) != 0 ? half.Y : -half.Y, (i & 4) != 0 ? half.Z : -half.Z);
            front = MathF.Max(front, t.Position.X + Rotations.Rotate(t.Rotation, corner * t.Scale).X);
        }
        return front;
    }

    static Vector3 Vec(System.Text.Json.Nodes.JsonNode? node) =>
        node is System.Text.Json.Nodes.JsonArray a && a.Count >= 3
            ? new Vector3(a[0]!.GetValue<float>(), a[1]!.GetValue<float>(), a[2]!.GetValue<float>())
            : Vector3.Zero;
}
