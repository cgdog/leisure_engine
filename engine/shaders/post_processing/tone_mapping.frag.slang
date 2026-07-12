struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Texture2D gSource;
[[vk::binding(0, 0)]] SamplerState gSourceSampler;

[[vk::push_constant]]
cbuffer ToneMappingConstants {
    float exposure;
    int enabled;
    int operatorType;
    float padding;
    float4 gSourceUvTransform;
};

float3 AcesFilm(float3 color) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((color * (a * color + b)) /
                    (color * (c * color + d) + e));
}

float InterleavedGradientNoise(float2 pixel) {
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float3 color =
        gSource.Sample(gSourceSampler, sourceUv).rgb *
        max(exposure, 0.0);
    if (enabled != 0) {
        color = operatorType == 0 ?
            color / (1.0 + color) : AcesFilm(color);
    }
    // Dither before the linear-to-sRGB attachment conversion so smooth,
    // low-luminance light falloff does not quantize into contour bands.
    color = max(color +
        (InterleavedGradientNoise(input.position.xy) - 0.5) / 255.0, 0.0);
    // The swapchain attachment is sRGB, so this remains linear.
    return float4(color, 1.0);
}
