struct PSInput {
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

[[vk::binding(0, 0)]]
TextureCube gSkyboxMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gSkyboxSampler;

[[vk::push_constant]]
cbuffer SkyboxConstants {
    float4x4 inverseViewProjMatrix;
    float skyboxIntensity;
    float3 padding;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float4 world_pos = mul(inverseViewProjMatrix, float4(input.ndc, 1.0, 1.0));
    float3 direction = normalize(world_pos.xyz / world_pos.w);
    float3 color = gSkyboxMap.SampleLevel(gSkyboxSampler, direction, 0.0).rgb;
    color *= skyboxIntensity;
    color = color / (color + float3(1.0, 1.0, 1.0));
    return float4(color, 1.0);
}
