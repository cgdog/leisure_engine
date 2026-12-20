struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);
[[vk::binding(1, 0)]] Sampler2D<float> gDepth : register(t1) : register(s1);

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
    float distance = ViewDistance(gDepth.Sample(depthUv).r);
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
    float4 center = gSource.Sample(sourceUv);
    float3 color = center.rgb;
    [unroll]
    for (int i = 0; i < 12; ++i) {
        color += gSource.Sample(sourceUv + taps[i] * stepUv).rgb;
    }
    return float4(color / 13.0, center.a);
}
