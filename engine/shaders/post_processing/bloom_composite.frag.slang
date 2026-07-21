struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);
[[vk::binding(1, 0)]] Sampler2D gBloom : register(t1) : register(s1);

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
    float4 scene = gSource.Sample(sourceUv);
    float3 bloom = gBloom.Sample(bloomUv).rgb;
    return float4(scene.rgb + bloom * max(intensity, 0.0), scene.a);
}
