struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;

[[vk::push_constant]]
cbuffer BloomBlurConstants {
    float2 texelSize;
    float2 direction;
    float radius;
    float3 padding;
    float4 gSourceUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 offset = texelSize * direction * max(radius, 0.1);
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float2 sourceOffset = offset * gSourceUvTransform.zw;
    float3 color =
        gSource.Sample(gSourceSampler, sourceUv).rgb * 0.227027;
    color += gSource.Sample(
        gSourceSampler, sourceUv + sourceOffset * 1.384615).rgb * 0.316216;
    color += gSource.Sample(
        gSourceSampler, sourceUv - sourceOffset * 1.384615).rgb * 0.316216;
    color += gSource.Sample(
        gSourceSampler, sourceUv + sourceOffset * 3.230769).rgb * 0.070270;
    color += gSource.Sample(
        gSourceSampler, sourceUv - sourceOffset * 3.230769).rgb * 0.070270;
    return float4(color, 1.0);
}
