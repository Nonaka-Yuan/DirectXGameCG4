// 輪郭線（インバーテッドハル）。頂点を外へ outlineWidth（メートル）押し出す。表を切って裏だけを描くので（pipelines.json の "cull": "front"）、
// 本体の外にはみ出した縁だけが見える。押し出す向きは法線か、物の中心から外（角の尖った形で切れ目が出ないように）。

struct WorldTransform
{
    float4x4 World;
    float4x4 WorldInverseTranspose;
};
ConstantBuffer<WorldTransform> gWorldTransform : register(b1);

struct Camera
{
    float4x4 View;
    float4x4 Projection;
    float3 cameraPos;
};
ConstantBuffer<Camera> gCamera : register(b2);

// ECS/Systems.cpp の OutlineConstants と同じ並び
struct OutlineConstants
{
    float4 color;      // 線形
    float width;       // メートル
    float fromCenter;  // 1 = 物の中心から外へ押し出す
    float2 pad;
};
ConstantBuffer<OutlineConstants> gOutline : register(b0);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
};

float4 main(VertexShaderInput input) : SV_POSITION
{
    const float4 worldPos = mul(input.position, gWorldTransform.World);
    float3 direction;
    if (gOutline.fromCenter != 0.0f)
    {
        // 物の中心（ワールド行列の位置）から、この頂点への向き
        direction = worldPos.xyz - gWorldTransform.World[3].xyz;
    }
    else
    {
        direction = mul(input.normal, (float3x3) gWorldTransform.WorldInverseTranspose);
    }
    const float len = length(direction);
    const float3 pushed = worldPos.xyz + (len > 1e-6f ? direction / len : 0.0f) * gOutline.width;
    return mul(mul(float4(pushed, 1.0f), gCamera.View), gCamera.Projection);
}
