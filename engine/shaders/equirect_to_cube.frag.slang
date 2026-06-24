// Fragment shader for equirectangular-to-cube map conversion
// Samples the equirectangular HDR map and writes to cube map face.

struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]]
Texture2D gEquirectMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gEquirectSampler;

static const float PI = 3.14159265359;

[[vk::push_constant]]
cbuffer BakeConstants {
    uint faceIndex;
    float roughness;
    float2 padding;
};

float3 CubeDirectionFromFaceUV(uint face, float2 uv) {
    float2 st = uv * 2.0 - 1.0;

    if (face == 0) return normalize(float3( 1.0, -st.y, -st.x));
    if (face == 1) return normalize(float3(-1.0, -st.y,  st.x));
    if (face == 2) return normalize(float3( st.x,  1.0,  st.y));
    if (face == 3) return normalize(float3( st.x, -1.0, -st.y));
    if (face == 4) return normalize(float3( st.x, -st.y,  1.0));
    return normalize(float3(-st.x, -st.y, -1.0));
}

// Convert direction to equirectangular UV
float2 DirToEquirectUV(float3 dir) {
    float phi = acos(dir.y);
    float theta = atan2(dir.z, dir.x);
    return float2(theta / (2.0 * PI) + 0.5, phi / PI);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 dir = CubeDirectionFromFaceUV(faceIndex, input.texcoord);
    float2 uv = DirToEquirectUV(dir);
    float3 color = gEquirectMap.Sample(gEquirectSampler, uv).rgb;
    return float4(color, 1.0);
}
