struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;
[[vk::binding(1, 0)]] Texture2D gBloom;
[[vk::binding(1, 0)]] SamplerState gBloomSampler;

[[vk::push_constant]]
cbuffer BloomCompositeConstants {
    float intensity;
    float3 padding;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 scene = gSource.Sample(gSourceSampler, input.texcoord).rgb;
    float3 bloom = gBloom.Sample(gBloomSampler, input.texcoord).rgb;
    return float4(scene + bloom * max(intensity, 0.0), 1.0);
}
