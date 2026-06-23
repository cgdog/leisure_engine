struct PSInput {
    float4 position : SV_Position;
    float3 direction : TEXCOORD0;
};

[[vk::binding(0, 0)]]
TextureCube gSkyboxMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gSkyboxSampler;

[[vk::push_constant]]
cbuffer SkyboxConstants {
    float4x4 viewProjMatrix;
    float skyboxIntensity;
    float3 padding;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 color = gSkyboxMap.Sample(gSkyboxSampler, normalize(input.direction)).rgb;
    color *= skyboxIntensity;
    color = color / (color + float3(1.0, 1.0, 1.0));
    return float4(color, 1.0);
}
