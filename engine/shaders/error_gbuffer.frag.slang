struct PSInput {
    float4 position : SV_Position;
};

struct GBufferOutput {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
};

[shader("fragment")]
GBufferOutput main(PSInput input) {
    const uint checker =
        (uint(input.position.x / 12.0) + uint(input.position.y / 12.0)) & 1;
    GBufferOutput output;
    output.albedo = checker == 0 ?
        float4(1.0, 0.0, 1.0, 1.0) : float4(0.08, 0.0, 0.08, 1.0);
    output.normal = float4(0.5, 0.5, 1.0, 1.0);
    output.material = float4(1.0, 0.0, 0.0, 0.0);
    return output;
}
