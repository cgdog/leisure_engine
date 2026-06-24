[[vk::binding(0, 0)]]
RWStructuredBuffer<float> gValues : register(u0);

[[vk::push_constant]]
cbuffer ComputeConstants {
    float multiplier;
    uint valueCount;
    float2 padding;
};

[numthreads(64, 1, 1)]
[shader("compute")]
void main(uint3 thread_id : SV_DispatchThreadID) {
    if (thread_id.x < valueCount) {
        gValues[thread_id.x] *= multiplier;
    }
}
