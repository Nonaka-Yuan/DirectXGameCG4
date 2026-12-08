using System.Numerics;
using EwanEngine;

namespace Sandbox;

/// <summary>
/// 床の区画（プレハブ）を、追う相手（プレイヤー）の前後に並べ続ける。前は aheadMeters 先まで足し、後ろは behindMeters より離れた区画を消す。
/// untilGone の物（ボス）が居なくなったら、前へ足すのをやめる（そこがステージの右の端になる）。シーンに1つ置く。
/// </summary>
/// <remarks>
/// 区画 i は x が i * chunkLength から (i + 1) * chunkLength まで（区画の真ん中に出す）。区画の根には印の StageChunk が付いている。
/// 今ある区画は毎回 StageChunk から数え直すので、C# の入れ替えでも二重に出ない。
/// 区画の中身（床・見えない壁）はプレハブに書く。中身を変えたいときは、プレハブを直すか、別のプレハブの名前を prefab に書く。
/// 端の壁: プレハブに上と下の壁（子の edgeTop・edgeBottom）を両方置いておき、出すときに片方を消す。どちらを残すかは区画の番号と edgeSeed から決める
/// （ばらばらに見えるが、同じ番号ならいつも同じ。同じ入力なら同じ結果にするため、乱数は使わない）。子が無いプレハブなら何もしない。
/// </remarks>
public sealed class StageChunks : Behaviour
{
    /// <summary>出す区画のプレハブ（根に StageChunk を付けておく）</summary>
    public string prefab = "StageChunk";
    /// <summary>区画1つの長さ（m。x の向き）。プレハブの床の長さと揃える</summary>
    public float chunkLength = 30.0f;
    /// <summary>追う相手（名前）</summary>
    public string target = "player";
    /// <summary>相手より前（右）に、ここまで区画を並べておく（m）。画面の右の端より先にする</summary>
    public float aheadMeters = 60.0f;
    /// <summary>相手より後ろ（左）へ、これより離れた区画は消す（m）。画面の左の端とボスの居る所より先にする</summary>
    public float behindMeters = 45.0f;
    /// <summary>この名前の物が居なくなったら、前へ足すのをやめる。空ならやめない</summary>
    public string untilGone = "Boss";
    /// <summary>上の端の壁（プレハブの子の名前）。区画ごとに、これか edgeBottom のどちらか一方だけを残す</summary>
    public string edgeTop = "EdgeTop";
    /// <summary>下の端の壁（プレハブの子の名前）</summary>
    public string edgeBottom = "EdgeBottom";
    /// <summary>上下の並びを変える数。変えると別の並びになる（同じ数ならいつも同じ並び）</summary>
    public int edgeSeed = 1;

    /// <summary>前へ足すのをやめたか（保存する）</summary>
    [SerializeField] bool stopped;
    /// <summary>やめたときの、いちばん前の区画の番号（保存する）</summary>
    [SerializeField] int lastIndex;

    readonly HashSet<int> have = new();
    bool reported;

    public override void Update()
    {
        if (chunkLength <= 0.0f)
        {
            Report($"[Sandbox] StageChunks: chunkLength must be more than 0 (now {chunkLength})");
            return;
        }
        if (World.Find(target) is not Entity who) { return; }

        float x = who.Transform.Position.X;
        int first = (int)MathF.Floor((x - behindMeters) / chunkLength);
        int last = (int)MathF.Floor((x + aheadMeters) / chunkLength);

        // 今ある区画を数える。後ろへ離れすぎた物は消す
        have.Clear();
        foreach (Entity chunk in World.Query("StageChunk"))
        {
            int index = IndexOf(chunk);
            if (index < first) { chunk.Destroy(); continue; }
            have.Add(index);
        }

        if (!stopped && untilGone != "" && World.Find(untilGone) == null)
        {
            stopped = true;
            lastIndex = have.Count > 0 ? have.Max() : last;
            Debug.Log($"[Sandbox] StageChunks: {untilGone} is gone, the stage ends at x {(lastIndex + 1) * chunkLength}");
        }
        if (stopped) { last = Math.Min(last, lastIndex); }

        for (int i = first; i <= last; ++i)
        {
            if (!have.Contains(i)) { Spawn(i); }
        }
    }

    /// <summary>区画の番号（真ん中に置いてあるので、x を長さで割って切り捨てる）</summary>
    int IndexOf(Entity chunk) => (int)MathF.Floor(chunk.Transform.Position.X / chunkLength);

    void Spawn(int index)
    {
        var position = new Vector3((index + 0.5f) * chunkLength, 0.0f, 0.0f);
        if (World.Instantiate(prefab, position) is not Entity chunk)
        {
            Report($"[Sandbox] StageChunks: prefab \"{prefab}\" was not found (resources/prefabs/{prefab}.json)");
            return;
        }
        // 端の壁は片方だけ残す
        string drop = EdgeIsTop(index) ? edgeBottom : edgeTop;
        if (drop != "") { chunk.FindChild(drop)?.Destroy(); }
    }

    /// <summary>
    /// 区画 index で上の壁を残すか。番号と edgeSeed を混ぜた数のいちばん上のビットで決める（ばらばらに見えて、いつも同じ）
    /// </summary>
    public bool EdgeIsTop(int index)
    {
        uint h = unchecked((uint)index * 0x9E3779B1u + (uint)edgeSeed * 0x85EBCA77u);
        h ^= h >> 16;
        h = unchecked(h * 0x7FEB352Du);
        h ^= h >> 15;
        h = unchecked(h * 0x846CA68Bu);
        h ^= h >> 16;
        return (h >> 31) == 0u;
    }

    /// <summary>毎回出ると読めないので、1回だけ問題として出す</summary>
    void Report(string message)
    {
        if (reported) { return; }
        reported = true;
        Debug.LogError(message);
    }
}
