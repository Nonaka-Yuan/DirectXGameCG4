// レイトレの影（DXR 1.1 のインライン RayQuery）。RT_SHADOWS でコンパイルした版（pipelines.json の "requires": "raytracing"）だけが含める。
// t2 に TLAS（描いているモデル全部が入った木。RenderSystem が毎フレーム作る）。Object3d.PS と Pbr.PS で共有
RaytracingAccelerationStructure gScene : register(t2);

// 画面の点ごとに少しずつ違う数（光線の向きをばらすため。柔らかい影の粒を目立たせない）
float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

// origin から direction へ tMax まで光線を飛ばし、何にも当たらなければ 1、当たれば 0
float TraceVisibility(float3 origin, float3 direction, float tMax)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.001f;
    ray.TMax = tMax;
    // 何かに当たった時点で終わり（一番近い物は要らない。影かどうかだけ）
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(gScene, RAY_FLAG_NONE, 0xFF, ray);
    query.Proceed();
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0f : 1.0f;
}

// 太陽に向けて光線を飛ばし、どれだけ光が届くか（0 = 影、1 = 日向）。
// softness（太陽の見かけの半径・ラジアン）が 0 なら1本（くっきり）、それより大きければ太陽の円盤の中でばらした4本の平均（縁がぼける）
float SunVisibility(float3 position, float3 normal, float3 toSun, float softness, float2 pixel)
{
    // 自分の面に当たらないよう、法線の向きに少し浮かせてから飛ばす
    const float3 origin = position + normal * 0.02f;
    const int count = softness > 0.0f ? 4 : 1;
    // 太陽の向きに直交する2本（円盤の中でずらす向き）
    const float3 helper = abs(toSun.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(helper, toSun));
    const float3 bitangent = cross(toSun, tangent);
    const float rotation = InterleavedGradientNoise(pixel) * 6.2831853f;

    float lit = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        float3 direction = toSun;
        if (count > 1)
        {
            // 円盤の中の点（黄金角で散らし、画面の点ごとに回す）
            const float r = sqrt((i + 0.5f) / count) * softness;
            const float a = i * 2.3999632f + rotation;
            direction = normalize(toSun + (tangent * cos(a) + bitangent * sin(a)) * r);
        }
        lit += TraceVisibility(origin, direction, 10000.0f);
    }
    return lit / count;
}

// 点光源・スポットライトへ光線を飛ばす。光の所の手前で止める（光を出している物そのものに当たらないように）
float LocalLightVisibility(float3 position, float3 normal, float3 toLight, float distance)
{
    const float3 origin = position + normal * 0.02f;
    return TraceVisibility(origin, toLight, max(distance - 0.05f, 0.001f));
}

// 物の影になって暗くなる所（AO）。法線のまわりへ短い光線を何本か飛ばし、radius の内に物があった割合で暗くする（1 = 何もない）。
// 向きは「真上ほど多く」（cos の重み）。並びは黄金比で散らし、画面の点ごとに回す（粒は残るが、本数を増やすと減る）
float AmbientVisibility(float3 position, float3 normal, float radius, int count, float2 pixel)
{
    const float3 origin = position + normal * 0.02f;
    const float3 helper = abs(normal.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(helper, normal));
    const float3 bitangent = cross(normal, tangent);
    const float rotation = InterleavedGradientNoise(pixel) * 6.2831853f;
    float open = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        const float u = (i + 0.5f) / count;
        const float v = frac(i * 0.618034f + InterleavedGradientNoise(pixel + 17.0f));
        const float r = sqrt(u);
        const float a = v * 6.2831853f + rotation;
        const float3 direction = normalize(tangent * (r * cos(a)) + bitangent * (r * sin(a)) + normal * sqrt(max(1.0f - u, 0.0f)));
        open += TraceVisibility(origin, direction, radius);
    }
    return open / max(count, 1);
}
