// Fragment shader for textured quad rendering
// Samples a texture using UV coordinates

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
};

// Combined image sampler at binding 0
[[vk::binding(0, 0)]]
Texture2D gTexture : register(t0);
[[vk::binding(0, 0)]]
SamplerState gSampler;

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float4 tex_color = gTexture.Sample(gSampler, input.texcoord);
    // Multiply texture color with vertex color for tinting
    return tex_color * float4(input.color, 1.0);
}
