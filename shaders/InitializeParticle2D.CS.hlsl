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

// 現在何個射出したか（空いているindex）を管理するカウンター。要素数は1でよい
RWStructuredBuffer<int> gFreeCounter : register(u1);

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
    }

    // 1024個のthreadが起動するが、カウンターの初期化は誰か1人がやれば良いので
    // particleIndex(DTid.x)が0番のthreadで処理することにしている
    if (particleIndex == 0)
    {
        gFreeCounter[0] = 0;
    }
}