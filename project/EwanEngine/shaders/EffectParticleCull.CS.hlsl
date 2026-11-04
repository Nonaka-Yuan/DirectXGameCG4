#include "EffectParticle.hlsli"

// 描く粒を集める（カメラが動くので毎回の描画で）。画面の外・消えている粒は描かない。
// 加算は順番に関係ないのでそのまま、半透明は距離の箱の数を数えて後で並べる（EffectParticleScatter.CS）

StructuredBuffer<NodeParams> gParams : register(t1);

RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<uint> gAlive : register(u2);
RWByteAddressBuffer gCounters : register(u4);
RWStructuredBuffer<uint> gDrawAdd : register(u5);
RWStructuredBuffer<uint> gNormalRaw : register(u6);
RWStructuredBuffer<uint> gHistogram : register(u8);
RWStructuredBuffer<uint> gKeys : register(u9);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gCounters.Load(kCounterAlive)) { return; }
    uint index = gAlive[id.x];
    Particle p = gParticles[index];
    NodeParams node = gParams[p.slot];
    if ((node.flags & kParamHidden) != 0u || p.color.a <= 0.0f || p.size <= 0.0f) { return; }

    // 画面の外。板の大きさのぶん余裕を見る（速さで伸びる分も）
    float radius = p.size;
    if ((node.flags & kParamAlignVelocity) != 0u) { radius += length(p.worldVelocity) * node.stretchSeconds; }
    float4 clip = mul(float4(p.position, 1.0f), gStep.viewProjection);
    float margin = radius * 3.0f;
    if (clip.w < -radius || abs(clip.x) > clip.w + margin || abs(clip.y) > clip.w + margin) { return; }

    if ((node.flags & kParamBlendNormal) == 0u)
    {
        uint position;
        gCounters.InterlockedAdd(kCounterAdd, 1u, position);
        gDrawAdd[position] = index;
        return;
    }

    // 遠い物ほど小さい番号（奥から手前へ描く）
    float distance = length(p.position - gStep.cameraPosition);
    float ratio = saturate(log(1.0f + distance) / log(1.0f + kSortFarDistance));
    uint bucket = (kSortBuckets - 1u) - min(uint(ratio * float(kSortBuckets - 1u)), kSortBuckets - 1u);

    uint position;
    gCounters.InterlockedAdd(kCounterNormal, 1u, position);
    gNormalRaw[position] = index;
    gKeys[position] = bucket;
    InterlockedAdd(gHistogram[bucket], 1u);
}
