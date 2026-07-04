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
    float4 gSourceUvTransform;
    float4 gBloomUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float2 bloomUv = input.texcoord * gBloomUvTransform.zw +
        gBloomUvTransform.xy;
    float3 scene = gSource.Sample(gSourceSampler, sourceUv).rgb;
    float3 bloom = gBloom.Sample(gBloomSampler, bloomUv).rgb;
    return float4(scene + bloom * max(intensity, 0.0), 1.0);
}
