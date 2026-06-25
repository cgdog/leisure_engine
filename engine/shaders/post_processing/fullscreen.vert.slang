struct VSOutput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[shader("vertex")]
VSOutput main(uint vertex_id : SV_VertexID) {
    VSOutput output;
    float2 position;
    if (vertex_id == 0) {
        position = float2(-1.0, -1.0);
    } else if (vertex_id == 1) {
        position = float2(3.0, -1.0);
    } else {
        position = float2(-1.0, 3.0);
    }
    output.position = float4(position, 0.0, 1.0);
    // The Vulkan RHI uses a negative-height viewport so regular scene
    // rendering keeps the engine's top-left framebuffer convention. Without
    // compensating here, every fullscreen pass flips its sampled input and a
    // post-process chain changes orientation based on its pass-count parity.
    output.texcoord = float2(
        position.x * 0.5 + 0.5,
        0.5 - position.y * 0.5);
    return output;
}
