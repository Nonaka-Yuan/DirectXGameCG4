struct Particle {
    float3 translate;
    float3 scale;
    float lifeTime;
    float3 velocity;
    float currentTime;
    float4 color;
};
static const uint kMaxParticles = 1024;
RWStructuredBuffer<Particle> gParticles : register(u0);

struct PerView
{
    float4x4 viewProjection;
    float4x4 billboardMatrix;
};

[numthreads(1024, 1, 1)]
void main( uint3 DTid : SV_DispatchThreadID ) {
    uint particleIndex = DTid.x;
    if (particleIndex < kMaxParticles) {
        gParticles[particleIndex] = (Particle) 0;
        gParticles[particleIndex].scale = float3(1.5f, 1.5f, 1.5f);
        gParticles[particleIndex].color = float4(1.0f, 1.0f, 1.0f,1.0f);
    }
    
}