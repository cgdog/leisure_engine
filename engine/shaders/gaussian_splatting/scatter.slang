[[vk::binding(0,0)]] StructuredBuffer<uint2> gKeys : register(t0);
[[vk::binding(1,0)]] StructuredBuffer<uint> gOffsets : register(t1);
[[vk::binding(2,0)]] RWStructuredBuffer<uint2> gOutput : register(u2);
struct Params { uint count; uint groups; uint shift; uint unused; };
[[vk::push_constant]] ConstantBuffer<Params> p;
groupshared uint digits[256];
[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    uint i=group.x*256+lane;
    uint2 key=i<p.count?gKeys[i]:uint2(0xffffffff,0);
    uint digit=(key.x>>p.shift)&15;
    digits[lane]=digit;
    GroupMemoryBarrierWithGroupSync();
    if(i>=p.count) return;
    // Deterministic local rank, independent of subgroup width and atomic order.
    uint rank=0;
    for(uint j=0;j<lane;++j) rank+=uint(digits[j]==digit);
    gOutput[gOffsets[digit*p.groups+group.x]+rank]=key;
}
