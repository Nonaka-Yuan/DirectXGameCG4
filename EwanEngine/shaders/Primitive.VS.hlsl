struct TransformationMatrix
{
    float4x4 WVP;
};
ConstantBuffer<TransformationMatrix> gTransformationMatrix : register(b0);

struct VertexInput
{
    float3 pos : POSITION;
    float4 color : COLOR;
};

struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR;
};

VertexShaderOutput main(VertexInput input)
{
    VertexShaderOutput output;
    output.position = mul(float4(input.pos, 1.0f), gTransformationMatrix.WVP);
    output.color = input.color;
    return output;
}