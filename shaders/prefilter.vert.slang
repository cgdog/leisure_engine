// Vertex shader for prefiltered environment map generation
// Renders a unit cube positioned at origin.

struct VSInput {
    float3 position : POSITION;
};

struct VSOutput {
    float4 position : SV_Position;
    float3 world_pos : TEXCOORD0;
};

[[vk::push_constant]]
cbuffer PushConstants {
    float4x4 viewProj;
};

[shader("vertex")]
VSOutput main(VSInput input) {
    VSOutput output;
    output.position = mul(viewProj, float4(input.position, 1.0));
    output.world_pos = input.position;
    return output;
}
