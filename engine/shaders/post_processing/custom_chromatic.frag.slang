struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;

[[vk::push_constant]]
cbuffer ChromaticConstants {
    float strength;
    float3 padding;
    float4 gSourceUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 centered = input.texcoord * 2.0 - 1.0;
    float2 offset = centered * strength * 0.01;
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float2 sourceOffset = offset * gSourceUvTransform.zw;
    float red = gSource.Sample(
        gSourceSampler, sourceUv + sourceOffset).r;
    float green = gSource.Sample(
        gSourceSampler, sourceUv).g;
    float blue = gSource.Sample(
        gSourceSampler, sourceUv - sourceOffset).b;
    return float4(red, green, blue, 1.0);
}
