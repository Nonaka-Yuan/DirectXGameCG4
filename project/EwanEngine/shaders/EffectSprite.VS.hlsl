#include "EffectCommon.hlsli"

// EffectSystem.cpp の SpriteGpu と同じ並び（16 バイトずつ）。**片方を変えたらもう片方も**
struct Sprite
{
    float3 position;
    float rotation; // ラジアン（画面の中での回転）
    float2 size;    // 横・縦（m）
    float2 pad0;
    float3 axis;    // 動く向き（kFlagVelocity のとき）
    float pad1;
    Surface surface;
};
StructuredBuffer<Sprite> gSprites : register(t0);

// 板1枚 = 三角形2枚 = 6頂点。頂点バッファは使わず、番号から角を作る
static const float2 kCorners[6] =
{
    float2(-0.5f, 0.5f), float2(0.5f, 0.5f), float2(-0.5f, -0.5f),
    float2(-0.5f, -0.5f), float2(0.5f, 0.5f), float2(0.5f, -0.5f),
};

VertexShaderOutput main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID)
{
    Sprite s = gSprites[instanceId];
    float2 corner = kCorners[vertexId];

    float3 right;
    float3 up;
    if (s.surface.flags & kFlagVelocity)
    {
        // 動く向きを縦にして、横はカメラから見て直角に（線の火花）
        up = s.axis;
        float3 toCamera = normalize(gCamera.position - s.position);
        right = cross(toCamera, up);
        float len = length(right);
        right = len > 1e-4f ? right / len : gCamera.right;
    }
    else
    {
        // カメラを向く。画面の中で rotation だけ回す
        float c = cos(s.rotation);
        float sn = sin(s.rotation);
        right = gCamera.right * c + gCamera.up * sn;
        up = -gCamera.right * sn + gCamera.up * c;
    }

    float3 world = s.position + right * (corner.x * s.size.x) + up * (corner.y * s.size.y);

    VertexShaderOutput output;
    output.position = mul(float4(world, 1.0f), gCamera.viewProjection);
    output.worldPosition = world;
    output.worldNormal = normalize(gCamera.position - s.position);
    FillSurface(output, s.surface, float2(corner.x + 0.5f, 0.5f - corner.y));
    return output;
}
