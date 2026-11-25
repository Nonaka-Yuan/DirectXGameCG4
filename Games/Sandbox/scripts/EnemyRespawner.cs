using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>消えた敵を、頼まれた秒の後に同じ場所へ出し直す。シーンに1つ置く</summary>
/// <remarks>待っている敵は保存されない（スクリプトの入れ替えで忘れる。再生し直せば元の数から始まる）</remarks>
public sealed class EnemyRespawner : Behaviour
{
    /// <summary>
    /// 出す所からこの距離（m・地面の上）に歩く物（CharacterBody）が居る間は、出さずに待つ。重なって出ると、押されて床を抜けるため。
    /// 箱の角どうし（0.7 + 0.7）に、出た更新で動く分（回避で 0.37）を足した値より大きくする
    /// </summary>
    public float clearRadius = 2.0f;

    sealed class Pending
    {
        public required string Prefab;
        public Transform Transform;
        public float SecondsLeft;
    }

    readonly List<Pending> waiting = new();

    public void Schedule(string prefab, Transform transform, float seconds)
    {
        waiting.Add(new Pending { Prefab = prefab, Transform = transform, SecondsLeft = seconds });
    }

    public override void Update()
    {
        // 後ろから回す（出した物を、回しながら消すため）
        for (int i = waiting.Count - 1; i >= 0; --i)
        {
            Pending pending = waiting[i];
            pending.SecondsLeft -= Time.DeltaTime;
            if (pending.SecondsLeft > 0.0f) { continue; }
            if (IsOccupied(pending.Transform.Position)) { continue; }

            waiting.RemoveAt(i);
            if (World.Instantiate(pending.Prefab, pending.Transform.Position, pending.Transform.Rotation) is not Entity entity)
            {
                Debug.LogError($"[Sandbox] EnemyRespawner: prefab \"{pending.Prefab}\" was not found");
                continue;
            }
            // 大きさを変えて置いた敵は、その大きさで戻す
            entity.Transform = pending.Transform;
        }
    }

    /// <summary>歩く物が近くに居るか。当たり（Physics）で調べないのは、回避の無敵の間は当たりが切れているため</summary>
    bool IsOccupied(Vector3 position)
    {
        foreach (Entity body in World.Query("CharacterBody"))
        {
            Vector3 d = body.Transform.Position - position;
            if (d.X * d.X + d.Z * d.Z < clearRadius * clearRadius) { return true; }
        }
        return false;
    }
}
