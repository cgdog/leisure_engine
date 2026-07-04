struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

struct PSOutput {
    float4 color0 : SV_Target0;
    float4 color1 : SV_Target1;
};

[shader("fragment")]
PSOutput main(PSInput input) {
    PSOutput output;
    output.color0 = float4(1.0, 0.0, 0.0, 1.0);
    output.color1 = float4(0.0, 1.0, 0.0, 1.0);
    return output;
}
