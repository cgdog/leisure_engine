struct PSInput {
    float4 position : SV_Position;
    float3 color : COLOR;
};

[[vk::push_constant]]
cbuffer GizmoConstants {
    float4x4 modelMatrix;
    float4x4 viewProjMatrix;
    float4 baseColorFactor;
};

struct GBufferOutput {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
};

[shader("fragment")]
GBufferOutput main(PSInput input) {
    GBufferOutput output;
    output.albedo = float4(input.color * baseColorFactor.rgb,
                           baseColorFactor.a);
    output.normal = float4(float3(0.5, 1.0, 0.5), 0.35);
    // Alpha marks an editor/debug visualization as unlit. This keeps gizmos
    // out of high-intensity local-light response and therefore out of bloom.
    output.material = float4(0.0, 1.0, 0.0, 1.0);
    return output;
}
