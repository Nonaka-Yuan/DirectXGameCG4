struct Particle
{
    float3 translate;
    float3 scale;
    float lifeTime;
    float3 velocity;
    float currentTime;
    float4 color;
};
static const uint kMaxParticles = 1024;
RWStructuredBuffer<Particle> gParticles : register(u0);

// FreeListの現在位置（スタックポインタ）。gFreeCounterから名前を変えて運用する
RWStructuredBuffer<int> gFreeListIndex : register(u1);
// 死んでいる（未使用の）ParticleのIndexを積んでおくスタック本体
RWStructuredBuffer<uint> gFreeList : register(u2);

struct PerView
{
    float4x4 viewProjection;
    float4x4 billboardMatrix;
};

[numthreads(1024, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint particleIndex = DTid.x;
    if (particleIndex < kMaxParticles)
    {
        gParticles[particleIndex] = (Particle) 0;
        // FreeListを連番で初期化
        gFreeList[particleIndex] = particleIndex;
    }

    // 1024個のthreadが起動するが、初期化は誰か1人がやれば良いので
    // particleIndex(DTid.x)が0番のthreadで処理することにしている
    if (particleIndex == 0)
    {
        // Indexが末尾を指すようにする（全枠が空いている状態）
        gFreeListIndex[0] = kMaxParticles - 1;
    }
}
