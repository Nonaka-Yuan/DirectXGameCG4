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
void main(uint3 DTid : SV_DispatchThreadID) {
    if (gEmitter.emit != 0) { // 射出許可が出たので射出
        RandomGenerator generator;
        generator.seed = (DTid + gPerFrame.time) * gPerFrame.time;
        for (uint countIndex = 0; countIndex < gEmitter.count; ++countIndex) {
            // カウント分Particleを射出する
            gParticles[countIndex].scale = generator.Generate3d();
            gParticles[countIndex].translate = generator.Generate3d();
            gParticles[countIndex].lifeTime = generator.Generate1d();
            gParticles[countIndex].velocity = generator.Generate3d();
            gParticles[countIndex].color.rgb = generator.Generate3d();
            gParticles[countIndex].currentTime = generator.Generate1d();
            gParticles[countIndex].color.a = 1.0f;
        }
    }
}
