#include "EffectParticle.hlsli"

// 半透明の粒を、距離の箱の順に並べる（箱の中の順番は気にしない。見分けがつかないくらい細かい）。
// gHistogram はこの時には箱ごとの始まりの場所（Housekeeping の mode 4 が直した）

RWByteAddressBuffer gCounters : register(u4);
RWStructuredBuffer<uint> gNormalRaw : register(u6);
RWStructuredBuffer<uint> gHistogram : register(u8);
RWStructuredBuffer<uint> gKeys : register(u9);
RWStructuredBuffer<uint> gDrawNormal : register(u10);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gCounters.Load(kCounterNormal)) { return; }
    uint position;
    InterlockedAdd(gHistogram[gKeys[id.x]], 1u, position);
    gDrawNormal[position] = gNormalRaw[id.x];
}
