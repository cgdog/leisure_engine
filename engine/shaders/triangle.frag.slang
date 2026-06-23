// Fragment shader for triangle rendering
// Input: interpolated color from vertex shader
// Output: final fragment color

struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    return float4(input.color, 1.0);
}
