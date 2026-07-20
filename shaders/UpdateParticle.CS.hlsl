struct Particle
{
    float3 translate;
    float3 scale;
    float lifeTime;
    float3 velocity;
    float currentTime;
    float4 color;
};
RWStructuredBuffer<Particle> gParticles : register(u0);

// FreeListの現在位置（スタックポインタ）
RWStructuredBuffer<int> gFreeListIndex : register(u1);
// 死んでいる（未使用の）ParticleのIndexを積んでおくスタック本体
RWStructuredBuffer<uint> gFreeList : register(u2);

// インスタンスごとに異なるバッファ容量を扱えるように、ルート定数(32bit constant)として
// 最大パーティクル数を毎回渡す（シェーダー側にベタ書きしない）
cbuffer MaxParticleCountBuffer : register(b2)
{
    uint gMaxParticleCount;
};

struct PerFrame
{
    float time;
    float deltaTime;
    // EmitParticle.CS側の乱数seedに使う射出通し番号。
    // このシェーダーでは使わないが、EmitParticle.CSとcbufferレイアウトを
    // 一致させるためにフィールドだけ揃えておく。
    uint emitCount;
};
ConstantBuffer<PerFrame> gPerFrame : register(b1);

// 1グループ最大1024スレッド。gMaxParticleCountが1024を超える場合は
// Dispatch側でグループ数を増やして対応する
[numthreads(1024, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint particleIndex = DTid.x;
    if (particleIndex < gMaxParticleCount)
    {
        if (gParticles[particleIndex].color.a != 0)
        {
            gParticles[particleIndex].translate += gParticles[particleIndex].velocity;
            gParticles[particleIndex].currentTime += gPerFrame.deltaTime;
            float alpha = 1.0f - (gParticles[particleIndex].currentTime / gParticles[particleIndex].lifeTime);
            gParticles[particleIndex].color.a = saturate(alpha);

            // alphaが0になったので、ここはFreeとする
            if (gParticles[particleIndex].color.a == 0)
            {
                // スケールに0を入れておいてVertexShader出力で棄却されるようにする
                gParticles[particleIndex].scale = float3(0.0f, 0.0f, 0.0f);

                int freeListIndex;
                InterlockedAdd(gFreeListIndex[0], 1, freeListIndex);
                // 最新のFreeListIndexの場所に死んだParticleのIndexを設定する
                if ((freeListIndex + 1) < (int) gMaxParticleCount)
                {
                    gFreeList[freeListIndex + 1] = particleIndex;
                }
                else
                {
                    // ここにくるはずはない。きたら何かが間違っているが、安全策をうっておく
                    InterlockedAdd(gFreeListIndex[0], -1, freeListIndex);
                }
            }
        }
    }
}
