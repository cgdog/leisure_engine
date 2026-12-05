struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);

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

// Inverse slope of the sRGB transfer curve at a linear-light value.
float LinearStepPerSrgbUnit(float value) {
    return value <= 0.0031308 ? 1.0 / 12.92 :
        (2.4 / 1.055) * pow(value, 1.0 - 1.0 / 2.4);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    float4 source = gSource.Sample(sourceUv);
    float3 color = source.rgb * max(exposure, 0.0);
    if (enabled != 0) {
        color = operatorType == 0 ?
            color / (1.0 + color) : AcesFilm(color);
    }
    // The attachment encodes sRGB. Limit dither to one stored code peak to
    // peak, including in the toe where the transfer curve is steepest.
    float noise = (InterleavedGradientNoise(input.position.xy) - 0.5) / 255.0;
    float3 linearStep = float3(LinearStepPerSrgbUnit(color.r),
        LinearStepPerSrgbUnit(color.g), LinearStepPerSrgbUnit(color.b));
    color = max(color + noise * linearStep, 0.0);
    return float4(color, source.a);
}
