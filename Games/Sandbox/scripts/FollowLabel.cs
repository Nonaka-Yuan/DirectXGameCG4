using EwanEngine;

namespace Sandbox;

/// <summary>
/// 3D の物に付いていく UI（UIRect の worldFollow）を、相手が居なくなったら消す（相手と一緒に消えるように）。
/// </summary>
/// <remarks>
/// UI は 3D の物の子にできない（UI の親は UI だけ）ので、相手を消しても一緒には消えない。エンジンは相手が見つからなければ出さないだけなので、ここで消す。
/// プレハブ resources/prefabs/HpGauge.json に付けてある。
/// </remarks>
public sealed class FollowLabel : Behaviour
{
    /// <summary>付いていく相手の名前（最初の更新で UIRect から読む）</summary>
    string? target;

    public override void Update()
    {
        if (target is null)
        {
            string? json = Entity.GetComponentJson("UIRect");
            target = json is null ? "" : System.Text.Json.Nodes.JsonNode.Parse(json)?["worldFollow"]?.GetValue<string>() ?? "";
        }
        if (target.Length > 0 && World.Find(target) is null) { Entity.Destroy(); }
    }
}
