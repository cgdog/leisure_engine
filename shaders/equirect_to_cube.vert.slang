// Vertex shader for equirectangular-to-cube map conversion
// Renders a unit cube positioned at origin; the fragment shader samples
// the equirectangular map and writes to the cube map face.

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
    output.world_pos = input.position;  // World-space position = direction from cube center
    return output;
}
