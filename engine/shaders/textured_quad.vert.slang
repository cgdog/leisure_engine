// Vertex shader for textured quad rendering
// Uses push constants for model matrix

struct VSInput {
    float3 position : POSITION;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
    float3 normal : NORMAL;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 texcoord : TEXCOORD;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 modelMatrix;
    float4 gTextureUvTransform;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    
    float4 worldPos = mul(modelMatrix, float4(input.position, 1.0));
    
    output.position = worldPos;
    output.color = input.color;
    output.texcoord = input.texcoord;
    return output;
}
