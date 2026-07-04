struct PSInput {
    float4 position : SV_Position;
    float4 color : COLOR;
    float2 texcoord : TEXCOORD;
};

[[vk::binding(1, 0)]]
Texture2D gParticleTexture : register(t1);
[[vk::binding(1, 0)]]
SamplerState gParticleSampler;

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColor;
    int useParticleTexture;
    float softEdge;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float4 sprite = float4(1.0, 1.0, 1.0, 1.0);
    if (useParticleTexture != 0) {
        sprite = gParticleTexture.Sample(gParticleSampler, input.texcoord);
    }

    float2 centered_uv = input.texcoord * 2.0 - 1.0;
    float radius = length(centered_uv);
    float edge_width = max(softEdge, 0.001);
    float radial_alpha = 1.0 - smoothstep(1.0 - edge_width, 1.0, radius);

    float4 color = baseColor * input.color * sprite;
    color.a *= radial_alpha;
    return color;
}
