[[vk::binding(0, 0)]]
RWStructuredBuffer<uint> gValues : register(u0);

[numthreads(8, 1, 1)]
[shader("compute")]
void main(uint3 thread_id : SV_DispatchThreadID) {
    if (thread_id.x < 16) {
        gValues[thread_id.x] = thread_id.x * 3 + 7;
    }
}
