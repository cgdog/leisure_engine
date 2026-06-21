// Fragment shader for irradiance convolution
// Convolves the environment cube map using a Lambertian BRDF.

struct PSInput {
    float4 position : SV_Position;
    float3 world_pos : TEXCOORD0;
};

[[vk::binding(0, 0)]]
TextureCube gEnvironmentMap : register(t0);
[[vk::binding(0, 0)]]
SamplerState gEnvSampler;

static const float PI = 3.14159265359;

[shader("fragment")]
float4 main(PSInput input) : SV_Target0 {
    float3 N = normalize(input.world_pos);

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
