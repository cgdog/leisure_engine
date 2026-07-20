struct VSOutput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D gSource : register(t0) : register(s0);

[[vk::push_constant]]
cbuffer PresentConstants {
    float4 gSourceUvTransform;
};

[shader("fragment")] float4 main(VSOutput input) : SV_Target {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
        gSourceUvTransform.xy;
    return gSource.Sample(sourceUv);
}
