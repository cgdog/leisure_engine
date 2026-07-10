struct PSInput {
    float4 position : SV_Position;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    const uint checker =
        (uint(input.position.x / 12.0) + uint(input.position.y / 12.0)) & 1;
    return checker == 0 ?
        float4(1.0, 0.0, 1.0, 1.0) : float4(0.08, 0.0, 0.08, 1.0);
}
