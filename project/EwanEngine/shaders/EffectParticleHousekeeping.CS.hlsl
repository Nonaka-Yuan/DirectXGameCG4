#include "EffectParticle.hlsli"

// 1スレッドで済む下ごしらえ。gPass.mode で選ぶ（EffectGpuParticles.cpp の PassMode と同じ番号）
//   0: 全部を消す（空きの一覧を埋める）
//   1: 動かす前（回す数を args に書く・次の一覧を空に）
//   2: 動かした後（次の一覧を今の一覧に）
//   3: 描く一覧を作る前（回す数を args に書く・描く一覧と箱を空に）
//   4: 描く一覧を集めた後（箱の数を始まりの場所に直す・描く数と並べ替えの回す数を args に書く）

RWStructuredBuffer<uint> gDead : register(u1);
RWByteAddressBuffer gCounters : register(u4);
RWByteAddressBuffer gArgs : register(u7);
RWStructuredBuffer<uint> gHistogram : register(u8);

void WriteDispatch(uint offset, uint count)
{
    gArgs.Store3(offset, uint3((count + 63u) / 64u, 1u, 1u));
}

[numthreads(1, 1, 1)]
void main()
{
    switch (gPass.mode)
    {
    case 0u:
        for (uint i = 0u; i < gStep.maxParticles; ++i)
        {
            gDead[i] = i;
        }
        gCounters.Store(kCounterDead, gStep.maxParticles);
        gCounters.Store(kCounterAlive, 0u);
        gCounters.Store(kCounterAliveNext, 0u);
        gCounters.Store(kCounterAdd, 0u);
        gCounters.Store(kCounterNormal, 0u);
        gCounters.Store(kCounterDropped, 0u);
        break;
    case 1u:
        WriteDispatch(kArgsPass, gCounters.Load(kCounterAlive));
        gCounters.Store(kCounterAliveNext, 0u);
        break;
    case 2u:
        gCounters.Store(kCounterAlive, gCounters.Load(kCounterAliveNext));
        break;
    case 3u:
        WriteDispatch(kArgsPass, gCounters.Load(kCounterAlive));
        gCounters.Store(kCounterAdd, 0u);
        gCounters.Store(kCounterNormal, 0u);
        for (uint i = 0u; i < kSortBuckets; ++i)
        {
            gHistogram[i] = 0u;
        }
        break;
    default:
    {
        uint sum = 0u;
        for (uint i = 0u; i < kSortBuckets; ++i)
        {
            uint count = gHistogram[i];
            gHistogram[i] = sum;
            sum += count;
        }
        WriteDispatch(kArgsScatter, sum);
        gArgs.Store4(kArgsDrawAdd, uint4(6u, gCounters.Load(kCounterAdd), 0u, 0u));
        gArgs.Store4(kArgsDrawNormal, uint4(6u, sum, 0u, 0u));
        break;
    }
    }
}
