// Fragment shader for irradiance convolution
// Convolves the environment cube map using a Lambertian BRDF.

struct PSInput {
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

[[vk::binding(0, 0)]]
TextureCube gEnvironmentMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gEnvSampler;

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

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = CubeDirectionFromFaceUV(faceIndex, input.texcoord);

    // Tangent space basis around N
    float3 up = abs(N.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 T = normalize(cross(up, N));
    float3 B = cross(N, T);

    float3 irradiance = float3(0.0, 0.0, 0.0);

    float sample_delta = 0.025;
    uint nr_samples = 0;

    for (float phi = 0.0; phi < 2.0 * PI; phi += sample_delta) {
        for (float theta = 0.0; theta < 0.5 * PI; theta += sample_delta) {
            // Spherical to Cartesian (in tangent space)
            float3 tangent_sample = float3(
                sin(theta) * cos(phi),
                sin(theta) * sin(phi),
                cos(theta)
            );

            // Tangent space to world space
            float3 sample_vec = T * tangent_sample.x + B * tangent_sample.y + N * tangent_sample.z;
            float3 sample_color = gEnvironmentMap.Sample(gEnvSampler, sample_vec).rgb;

            irradiance += sample_color * cos(theta) * sin(theta);
            nr_samples++;
        }
    }

    irradiance = PI * irradiance / float(nr_samples);

    return float4(irradiance, 1.0);
}
