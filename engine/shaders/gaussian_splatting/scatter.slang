[[vk::binding(0,0)]] StructuredBuffer<uint2> gKeys : register(t0);
[[vk::binding(1,0)]] StructuredBuffer<uint> gOffsets : register(t1);
[[vk::binding(2,0)]] RWStructuredBuffer<uint2> gOutput : register(u2);
struct Params { uint count; uint groups; uint shift; uint unused; };
[[vk::push_constant]] ConstantBuffer<Params> p;
// Each bin records the participating lanes as eight 32-bit words. Prefix
// popcounts give a stable rank without comparing against every earlier lane.
// These are logical lane bits, independent of the device's subgroup width.
groupshared Atomic<uint> masks[16 * 8];
[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    uint i=group.x*256+lane;
    uint2 key=i<p.count?gKeys[i]:uint2(0xffffffff,0);
    uint digit=(key.x>>p.shift)&15;
    if(lane<16*8) masks[lane].store(0);
    GroupMemoryBarrierWithGroupSync();
    uint word=lane>>5;
    uint bit=1u<<(lane&31);
    if(i<p.count) masks[digit*8+word].or(bit);
    GroupMemoryBarrierWithGroupSync();
    if(i>=p.count) return;
    uint rank=countbits(masks[digit*8+word].load()&(bit-1));
    for(uint j=0;j<word;++j) rank+=countbits(masks[digit*8+j].load());
    gOutput[gOffsets[digit*p.groups+group.x]+rank]=key;
}
