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

// 現在何個射出したか（空いているindex）を管理するカウンター
RWStructuredBuffer<int> gFreeCounter : register(u1);

static const uint kMaxParticles = 1024;

struct EmitterSphere
{
    float3 translate;
    float radius;
    uint count;
    float frequency;
    float frequencyTime;
    uint emit;
};
ConstantBuffer<EmitterSphere> gEmitter : register(b0);

struct PerFrame
{
    float time;
    float deltaTime;
};
ConstantBuffer<PerFrame> gPerFrame : register(b1);

// 3Dベクトルから3Dベクトルの疑似乱数を生成する関数
float3 rand3dTo3d(float3 value)
{
    return frac(sin(float3(
        dot(value, float3(127.1, 311.7, 74.7)),
        dot(value, float3(269.5, 183.3, 246.1)),
        dot(value, float3(113.5, 271.9, 124.6))
    )) * 43758.5453123);
}

class RandomGenerator
{
    float3 seed;
    float3 Generate3d()
    {
        seed = rand3dTo3d(seed);
        return seed;
    }
    float Generate1d()
    {
        float result = rand3dTo3d(seed).x;
        seed.x = result;
        return result;
    }
};

// 今回スレッド数は1。複数のEmitterを扱い、同時に処理したいような場合は適宜スレッド数を増やすと良い
[numthreads(1, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (gEmitter.emit != 0)
    { // 射出許可が出たので射出
        RandomGenerator generator;
        generator.seed = (DTid + gPerFrame.time) * gPerFrame.time;

        for (uint countIndex = 0; countIndex < gEmitter.count; ++countIndex)
        {
            int particleIndex;
            // gFreeCounter[0]に1を足し、足す前の値をparticleIndexに格納する
            InterlockedAdd(gFreeCounter[0], 1, particleIndex);

            // 最大数よりもparticleの数が少なければ射出可能
            if (particleIndex < kMaxParticles)
            {
                // Particleの初期化
                gParticles[particleIndex].scale = generator.Generate3d();
                gParticles[particleIndex].translate = generator.Generate3d();
                gParticles[particleIndex].lifeTime = generator.Generate1d();
                gParticles[particleIndex].velocity = (generator.Generate3d() - 0.5f) * 0.05f; // -0.025〜0.025、全方位
                gParticles[particleIndex].color.rgb = generator.Generate3d();
                gParticles[particleIndex].currentTime = generator.Generate1d();
                gParticles[particleIndex].color.a = generator.Generate1d();;
            }
            // もしすでに溢れていたら、新しく発生させることはできないので、特になにもしない
        }
    }
}
