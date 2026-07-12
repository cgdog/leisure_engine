struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;
[[vk::binding(1, 0)]] Texture2D gDepth;
[[vk::binding(1, 0)]] SamplerState gDepthSampler;

[[vk::push_constant]]
cbuffer DepthOfFieldConstants {
    float2 texelSize;
    float2 projectionZ;
    float focusDistance;
    float focusRange;
    float aperture;
    float maxBlurRadius;
    float4 gSourceUvTransform;
    float4 gDepthUvTransform;
};

float ViewDistance(float depth) {
    return abs(projectionZ.y / max(abs(depth + projectionZ.x), 0.000001));
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
                      gSourceUvTransform.xy;
    float2 depthUv = input.texcoord * gDepthUvTransform.zw +
                     gDepthUvTransform.xy;
    float distance = ViewDistance(gDepth.Sample(gDepthSampler, depthUv).r);
    float coc = saturate(abs(distance - focusDistance) /
                         max(focusRange, 0.0001) * aperture);
    float2 stepUv = texelSize * (coc * maxBlurRadius);
    static const float2 taps[12] = {
        float2(1.0, 0.0), float2(-1.0, 0.0),
        float2(0.0, 1.0), float2(0.0, -1.0),
        float2(0.707, 0.707), float2(-0.707, 0.707),
        float2(0.707, -0.707), float2(-0.707, -0.707),
        float2(0.5, 0.0), float2(-0.5, 0.0),
        float2(0.0, 0.5), float2(0.0, -0.5)
    };
    float3 color = gSource.Sample(gSourceSampler, sourceUv).rgb;
    [unroll]
    for (int i = 0; i < 12; ++i) {
        color += gSource.Sample(gSourceSampler,
                                sourceUv + taps[i] * stepUv).rgb;
    }
    return float4(color / 13.0, 1.0);
}
