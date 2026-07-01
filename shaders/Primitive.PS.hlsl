struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR;
};

float4 main(VertexShaderOutput input) : SV_TARGET
{
    return input.color;
}