struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] Sampler2D<float> gSource : register(t0) : register(s0);

[[vk::push_constant]]
cbuffer DepthSnapshotConstants {
    float4 gSourceUvTransform;
};

[shader("fragment")]
float main(PSInput input) : SV_Target0 {
    float2 sourceUv = input.texcoord * gSourceUvTransform.zw +
                      gSourceUvTransform.xy;
    return gSource.Sample(sourceUv).r;
}
