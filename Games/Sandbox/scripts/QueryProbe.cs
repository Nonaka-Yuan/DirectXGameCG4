using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 部品どうしの呼び出しと「探す」機能を試して、結果を public なフィールドに置く（台本 character_body が読む）。
/// </summary>
public sealed class QueryProbe : Behaviour
{
    public Vector3 rayOrigin;
    public Vector3 rayDirection = new(0.0f, 0.0f, 1.0f);
    public string rayLayers = "";
    public float overlapRadius = 2.0f;
    /// <summary>true にすると1回、hitTarget の Health に当てる</summary>
    public bool hitNow;
    public string hitTarget = "Target";

    public string rayEntity = "";
    public float rayDistance;
    public float rayNormalZ;
    public int overlapCount;
    public string rayIgnoringSelf = "";
    public string childOfFirst = "";
    public string childOfSecond = "";
    public string parentOfChild = "";
    public string missingChild = "";
    public bool foundOwnBehaviour;
    public bool foundMissingBehaviour;

    public override void Start()
    {
        // 同じプレハブを2体。子の名前は Part と Part#2 に付け直されるが、どちらも "Part" で自分の子が見つかる
        Entity? first = World.Instantiate("probe_pair", new Vector3(-30.0f, 0.0f, -30.0f));
        Entity? second = World.Instantiate("probe_pair", new Vector3(-30.0f, 0.0f, -34.0f));
        childOfFirst = first?.FindChild("Part")?.Name ?? "";
        childOfSecond = second?.FindChild("Part")?.Name ?? "";
        parentOfChild = second?.FindChild("Part")?.Parent?.Name ?? "";
        missingChild = second?.FindChild("NoSuchChild")?.Name ?? "(none)";
        foundOwnBehaviour = Entity.GetComponent<QueryProbe>() == this;
        foundMissingBehaviour = Entity.GetComponent<Health>() is not null;
    }

    public override void Update()
    {
        RayHit? hit = Physics.Raycast(rayOrigin, rayDirection, 100.0f, rayLayers);
        rayEntity = hit?.Entity.Name ?? "";
        rayDistance = hit?.Distance ?? -1.0f;
        rayNormalZ = hit?.Normal.Z ?? 0.0f;

        // 始点が自分の Collider の中でも、自分を除けば先の物が見つかる
        Vector3 self = Transform.Position + new Vector3(0.0f, 0.5f, 0.0f);
        rayIgnoringSelf = Physics.Raycast(self, new Vector3(0.0f, 0.0f, 1.0f), 100.0f, "", Entity)?.Entity.Name ?? "";

        overlapCount = Physics.OverlapSphere(Transform.Position, overlapRadius, "Probed", Entity).Length;

        if (hitNow)
        {
            hitNow = false;
            World.Find(hitTarget)?.GetComponent<Health>()?.TakeHit(25.0f, 10.0f, Vector3.Zero);
        }
    }
}
