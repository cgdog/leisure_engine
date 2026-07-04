struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;

[[vk::push_constant]]
cbuffer VignetteConstants {
    float intensity;
    float smoothness;
    float roundness;
    float padding;
    float4 gSourceUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float3 color = gSource.Sample(gSourceSampler, sourceUv).rgb;
    float2 centered = input.texcoord * 2.0 - 1.0;
    centered.x *= lerp(1.0, 0.75, saturate(roundness));
    float distance_from_center = dot(centered, centered);
    float edge = smoothstep(
        max(0.0, 1.0 - smoothness), 1.0, distance_from_center);
    float vignette = 1.0 - edge * saturate(intensity);
    return float4(color * vignette, 1.0);
}
