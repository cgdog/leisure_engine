struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);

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
    float red = gSource.Sample(sourceUv + sourceOffset).r;
    float green = gSource.Sample(sourceUv).g;
    float blue = gSource.Sample(sourceUv - sourceOffset).b;
    return float4(red, green, blue, gSource.Sample(sourceUv).a);
}
