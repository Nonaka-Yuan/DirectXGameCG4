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
            int freeListIndex;
            // FreeListのIndexを1つ前に設定し、現在のIndexを取得する
            InterlockedAdd(gFreeListIndex[0], -1, freeListIndex);

            if (0 <= freeListIndex && freeListIndex < (int) kMaxParticles)
            {
                uint particleIndex = gFreeList[freeListIndex];

                // 取得できたParticleIndexに対してParticleの初期値を入れていく
                gParticles[particleIndex].scale = generator.Generate3d();
                gParticles[particleIndex].translate = generator.Generate3d();
                gParticles[particleIndex].lifeTime = generator.Generate1d();
                gParticles[particleIndex].velocity = (generator.Generate3d() - 0.5f) * 0.05f; // -0.025〜0.025、全方位
                gParticles[particleIndex].color.rgb = generator.Generate3d();
                gParticles[particleIndex].currentTime = 0.0f;
                gParticles[particleIndex].color.a = 1.0f;
            }
            else
            {
                // 発生させられなかったので、減らしてしまった分をもとに戻す。
                // これを忘れると発生させられなかった分だけどんどんIndexが減ってしまう
                InterlockedAdd(gFreeListIndex[0], 1, freeListIndex);
                // Emit中にParticleは消えないので、この後発生させることはないためbreakして終わらせる
                break;
            }
        }
        // つまり、Emit終了時にParticleに空きがない場合、gFreeListIndex[0]は常に-1である
    }
}
