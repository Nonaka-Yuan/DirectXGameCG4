#include "Particle2D.hlsli"

// GPUParticle.h の GPUParticle::Particle と1:1でレイアウトを合わせること
struct Particle {
    float3 translate;
    float3 scale;
    float lifeTime;
    float3 velocity;
    float currentTime;
    float4 color;
};
StructuredBuffer<Particle> gParticles : register(t0);

struct PerView {
    float4x4 viewProjection;
    float4x4 billboardMatrix;
};
ConstantBuffer<PerView> gPerView : register(b0);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
};

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    VertexShaderOutput output;

    Particle particle = gParticles[instanceId];

    // billboardMatrix の行はカメラの軸（0:右 1:上 2:前）。
    float3 cameraRight = gPerView.billboardMatrix[0].xyz;
    float3 cameraUp = gPerView.billboardMatrix[1].xyz;

    // --- 進行方向へ向ける ---
    // 板の +Y を「速度を画面へ落とした向き」に合わせる。こうすると
    // **縦に伸ばした粒がそのまま飛んでいく向きの筋になる**（破片・火花）。
    //
    // 粒ごとの回転角は持っていないが、速度は構造体に入っているので追加の情報は要らない。
    // 縦横が同じ大きさで、絵が放射対称なら見た目は変わらないので、
    // 既存の丸い粒（噴射）はこの変更の影響を受けない。
    float2 screenVelocity = float2(dot(particle.velocity, cameraRight), dot(particle.velocity, cameraUp));
    float velocityLength = length(screenVelocity);

    float3 axisRight = cameraRight;
    float3 axisUp = cameraUp;
    if (velocityLength > 1e-6f)
    {
        float2 dir = screenVelocity / velocityLength;
        axisUp = cameraRight * dir.x + cameraUp * dir.y;
        axisRight = cameraRight * dir.y - cameraUp * dir.x; // それに直交する向き
    }

    float4x4 worldMatrix = gPerView.billboardMatrix;
    worldMatrix[0].xyz = axisRight * particle.scale.x;
    worldMatrix[1].xyz = axisUp * particle.scale.y;
    worldMatrix[2].xyz *= particle.scale.z;
    worldMatrix[3].xyz = particle.translate;

    output.position = mul(input.position, mul(worldMatrix, gPerView.viewProjection));
    output.texcoord = input.texcoord;
    output.color = particle.color;

    return output;
}
