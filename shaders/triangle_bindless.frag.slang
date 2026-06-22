// Fragment shader using Bindless Descriptor Indexing
// Demonstrates dynamic indexing of texture arrays without descriptor set updates

// Declare bindless texture array (non-uniform indexing enabled)
[[vk::binding(0, 0)]]
Texture2D textures[] : register(t0);
[[vk::binding(1, 0)]]
SamplerState gSampler : register(s0);

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    // Use non-uniform indexing to access texture array
    // In real applications, this index would come from vertex data or push constants
    uint textureIndex = 0;  // Example: use first texture
    
    // Sample from bindless texture array
    float4 texColor = textures[NonUniformResourceIndex(textureIndex)].Sample(gSampler, input.position.xy);
    
    // Combine with vertex color
    return float4(input.color * texColor.rgb, 1.0);
}
