// Fragment shader for prefiltered environment map (specular IBL)
// Uses GGX importance sampling with Hammersley sequence.

struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]] SamplerCube gEnvironmentMap : register(t0) : register(s0);

[[vk::push_constant]]
cbuffer PrefilterConstants {
    uint faceIndex;
    float roughness;
    float2 padding;
};

static const float PI = 3.14159265359;
static const uint SAMPLE_COUNT = 1024;

float3 CubeDirectionFromFaceUV(uint face, float2 uv) {
    float2 st = uv * 2.0 - 1.0;

    if (face == 0) return normalize(float3( 1.0, -st.y, -st.x));
    if (face == 1) return normalize(float3(-1.0, -st.y,  st.x));
    if (face == 2) return normalize(float3( st.x,  1.0,  st.y));
    if (face == 3) return normalize(float3( st.x, -1.0, -st.y));
    if (face == 4) return normalize(float3( st.x, -st.y,  1.0));
    return normalize(float3(-st.x, -st.y, -1.0));
}

// Van der Corput radical inverse
float RadicalInverse_VdC(uint bits) {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10; // / 0x100000000
}

// Hammersley 2D sequence
float2 Hammersley(uint i, uint N) {
    return float2(float(i) / float(N), RadicalInverse_VdC(i));
}

// GGX importance sampling
float3 ImportanceSampleGGX(float2 Xi, float3 N, float roughness) {
    float a = roughness * roughness;

    float phi = 2.0 * PI * Xi.x;
    float cos_theta = sqrt((1.0 - Xi.y) / (1.0 + (a * a - 1.0) * Xi.y));
    float sin_theta = sqrt(1.0 - cos_theta * cos_theta);

    // From spherical to Cartesian (tangent space H vector)
    float3 H;
    H.x = cos(phi) * sin_theta;
    H.y = sin(phi) * sin_theta;
    H.z = cos_theta;

    // From tangent space to world space
    float3 up = abs(N.z) < 0.999 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    float3 T = normalize(cross(up, N));
    float3 B = cross(N, T);

    float3 sample_vec = T * H.x + B * H.y + N * H.z;
    return normalize(sample_vec);
}

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = CubeDirectionFromFaceUV(faceIndex, input.texcoord);
    float3 R = N;
    float3 V = R;

    float3 prefiltered_color = float3(0.0, 0.0, 0.0);
    float total_weight = 0.0;

    for (uint i = 0; i < SAMPLE_COUNT; ++i) {
        float2 Xi = Hammersley(i, SAMPLE_COUNT);
        float3 H = ImportanceSampleGGX(Xi, N, roughness);
        float3 L = normalize(2.0 * dot(V, H) * H - V);

        float NdotL = max(dot(N, L), 0.0);
        if (NdotL > 0.0) {
            // The source is the base environment. Implicit derivatives are
            // undefined here because visibility varies across the pixel quad.
            prefiltered_color += gEnvironmentMap.SampleLevel(L, 0.0).rgb * NdotL;
            total_weight += NdotL;
        }
    }

    prefiltered_color = prefiltered_color / max(total_weight, 0.001);

    return float4(prefiltered_color, 1.0);
}
