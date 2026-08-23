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

// GPUParticle::LifeCurve と1:1でレイアウトを合わせること（cbufferパッキング）。
// 寿命に沿って大きさと色を変える設定。開始時の値を覚えておく必要がないように、
// **毎フレーム掛ける／寄せる**形にしてある（Particleの構造体を太らせないため）。
struct LifeCurve
{
    float3 endColor;    // 寿命の終わりに向かって寄っていく色
    float colorRate;    // 1フレームあたり endColor へ寄せる割合。0で色は変わらない
    float scalePerFrame; // 1フレームあたりの大きさの倍率。1で変わらない
    float3 padding;
};
ConstantBuffer<LifeCurve> gLifeCurve : register(b3);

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

            // 寿命に沿った大きさと色の変化。
            // 開始時の値を持たずに済ませたいので、毎フレーム掛ける／寄せる形にしている
            gParticles[particleIndex].scale *= gLifeCurve.scalePerFrame;
            gParticles[particleIndex].color.rgb = lerp(
                gParticles[particleIndex].color.rgb, gLifeCurve.endColor, gLifeCurve.colorRate);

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
