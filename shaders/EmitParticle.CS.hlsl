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

// GPUParticle::EmitterSphere と1:1でレイアウトを合わせること（cbufferパッキング）
struct EmitterSphere
{
    float3 translate;
    float radius;
    uint count;
    float frequency;
    float frequencyTime;
    uint emit;

    float3 minScale;
    float padScale0;
    float3 maxScale;
    float padScale1;

    float3 minVelocity;
    float padVelocity0;
    float3 maxVelocity;
    float padVelocity1;

    float minLifeTime;
    float maxLifeTime;
    float2 padLifeTime;

    float3 minColor;
    float padColor0;
    float3 maxColor;
    float padColor1;
};
ConstantBuffer<EmitterSphere> gEmitter : register(b0);

struct PerFrame
{
    float time;
    float deltaTime;
    // 射出(Emit)が実際に発生するたびに+1される通し番号。乱数seedのベースに使う。
    // (以前はtimeを2乗してseedにしていたため、時間経過でfloat32の精度が落ち、
    //  連続フレームでseedがほぼ変化しなくなって乱数が固定化する不具合があった)
    uint emitCount;
};
ConstantBuffer<PerFrame> gPerFrame : register(b1);

// ---- PCGハッシュベースの疑似乱数 ----
// sin()/frac()ベースの乱数はfloatの精度に依存しており、入力(seed)が大きくなると
// 精度が劣化して出力がほぼ固定値になってしまう問題があった。
// 整数のビット演算のみで完結するPCGハッシュは、入力がuint32の範囲でオーバーフロー
// してもmod 2^32でラップするだけで破綻せず、常に一様な分布を保つ。
uint PcgHash(uint input)
{
    uint state = input * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

// 上位24bitを使って[0, 1)にマッピングする（float32の仮数部でちょうど正確に表現できる範囲）
float HashToFloat01(uint h)
{
    return (h & 0x00FFFFFFu) / 16777216.0f;
}

class RandomGenerator
{
    uint state;

    float Generate1d()
    {
        state = PcgHash(state);
        return HashToFloat01(state);
    }
    float3 Generate3d()
    {
        return float3(Generate1d(), Generate1d(), Generate1d());
    }
    // 0〜1の乱数を[minValue, maxValue]の範囲にマッピングする
    float3 GenerateRange3d(float3 minValue, float3 maxValue)
    {
        return minValue + Generate3d() * (maxValue - minValue);
    }
    float GenerateRange1d(float minValue, float maxValue)
    {
        return minValue + Generate1d() * (maxValue - minValue);
    }
    // center を中心に、半径radiusの球の内部にほぼ均等に散らばる位置を生成する
    float3 GenerateSphere(float3 center, float radius)
    {
        float3 dir = Generate3d() * 2.0f - 1.0f; // -1〜1 の方向ベクトル（近似）
        if (length(dir) < 1e-5f)
        {
            dir = float3(0.0f, 1.0f, 0.0f);
        }
        dir = normalize(dir);
        // 体積が半径に対して均等になるように立方根でスケールする
        float r = radius * pow(Generate1d(), 1.0f / 3.0f);
        return center + dir * r;
    }
};

// 今回スレッド数は1。複数のEmitterを扱い、同時に処理したいような場合は適宜スレッド数を増やすと良い
[numthreads(1, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (gEmitter.emit != 0)
    { // 射出許可が出たので射出
        RandomGenerator generator;
        // emitCountは射出のたびにしか増えない整数なので、timeのように大きくなり続けても
        // 精度が劣化することはない。DTid.xも混ぜて複数スレッド化した場合にも備えている。
        generator.state = gEmitter.count * 9781u + gPerFrame.emitCount * 747796405u + DTid.x * 6271u + 1u;

        for (uint countIndex = 0; countIndex < gEmitter.count; ++countIndex)
        {
            int freeListIndex;
            // FreeListのIndexを1つ前に設定し、現在のIndexを取得する
            InterlockedAdd(gFreeListIndex[0], -1, freeListIndex);

            if (0 <= freeListIndex && freeListIndex < (int) gMaxParticleCount)
            {
                uint particleIndex = gFreeList[freeListIndex];

                // 取得できたParticleIndexに対してParticleの初期値を入れていく
                // min/maxレンジを使ってばらつきを持たせる
                gParticles[particleIndex].scale = generator.GenerateRange3d(gEmitter.minScale, gEmitter.maxScale);
                gParticles[particleIndex].translate = generator.GenerateSphere(gEmitter.translate, gEmitter.radius);
                gParticles[particleIndex].lifeTime = generator.GenerateRange1d(gEmitter.minLifeTime, gEmitter.maxLifeTime);
                gParticles[particleIndex].velocity = generator.GenerateRange3d(gEmitter.minVelocity, gEmitter.maxVelocity);
                gParticles[particleIndex].color.rgb = generator.GenerateRange3d(gEmitter.minColor, gEmitter.maxColor);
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
