struct PSInput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float4 params : TEXCOORD1;
};

[[vk::binding(0, 0)]]
Texture2D gTexture;
[[vk::binding(0, 0)]]
SamplerState gTextureSampler;

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float4 sampled = gTexture.Sample(gTextureSampler, input.uv);
    return sampled * input.color;
}
