[[vk::binding(0,0)]] StructuredBuffer<uint> gInput : register(t0);
[[vk::binding(1,0)]] StructuredBuffer<uint> gSums : register(t1);
[[vk::binding(2,0)]] RWStructuredBuffer<uint> gOutput : register(u2);
struct Params { uint count; };
[[vk::push_constant]] ConstantBuffer<Params> p;
[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 tid:SV_DispatchThreadID) {
    uint i=tid.x;
    if(i<p.count) gOutput[i]=gInput[i]+gSums[i/256];
}
