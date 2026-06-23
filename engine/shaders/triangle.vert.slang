// Vertex shader for triangle rendering with rotation
// Uses push constants directly for MoltenVK compatibility

struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

// Push constant containing uniform data (rotation matrix)
// Using mat4 directly instead of BDA for MoltenVK compatibility
[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    
    // Apply rotation transformation directly from push constants
    float4 worldPos = mul(modelMatrix, float4(input.position, 1.0));
    
    output.position = worldPos;
    output.color = input.color;
    return output;
}
