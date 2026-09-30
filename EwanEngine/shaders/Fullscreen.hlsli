// 画面全体に対してPixelShaderをかける処理（ポストエフェクト）の共通頂点出力。
//
// PSで何を使うかを考えて、必要なものだけを構造体にする。
// ここでは RenderTexture の中身を取り出して出力するだけなので、
// 必須の position と、サンプリング位置になる texcoord の2つで足りる。
struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
};
