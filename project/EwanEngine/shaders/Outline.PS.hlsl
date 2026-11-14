// 輪郭線の色（線形。光は受けない）
struct OutlineConstants
{
    float4 color;
    float width;
    float fromCenter;
    float2 pad;
};
ConstantBuffer<OutlineConstants> gOutline : register(b0);

float4 main() : SV_TARGET0
{
    return float4(gOutline.color.rgb, 1.0f);
}
