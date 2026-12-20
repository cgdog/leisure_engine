[[vk::binding(0,0)]] StructuredBuffer<uint2> gKeys : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<uint> gHistogram : register(u1);
struct Params { uint count; uint groups; uint shift; uint unused; };
[[vk::push_constant]] ConstantBuffer<Params> p;
groupshared Atomic<uint> histogram[16];
[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    if(lane<16) histogram[lane].store(0);
    GroupMemoryBarrierWithGroupSync();
    uint i=group.x*256+lane;
    if(i<p.count) histogram[(gKeys[i].x>>p.shift)&15].add(1);
    GroupMemoryBarrierWithGroupSync();
    if(lane<16) gHistogram[lane*p.groups+group.x]=histogram[lane].load();
}
