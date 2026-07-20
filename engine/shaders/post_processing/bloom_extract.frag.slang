struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);

[[vk::push_constant]]
cbuffer BloomExtractConstants {
    float threshold;
    float softKnee;
    float2 padding;
    float4 gSourceUvTransform;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float3 color = gSource.Sample(sourceUv).rgb;
    float brightness = max(color.r, max(color.g, color.b));
    float knee = max(threshold * softKnee, 0.0001);
    float soft = saturate((brightness - threshold + knee) / (2.0 * knee));
    soft = soft * soft * knee;
    float contribution =
        max(brightness - threshold, soft) / max(brightness, 0.0001);
    return float4(color * contribution, 1.0);
}
