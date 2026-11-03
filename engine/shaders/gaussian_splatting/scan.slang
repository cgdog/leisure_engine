[[vk::binding(0,0)]] StructuredBuffer<uint> gInput : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<uint> gOutput : register(u1);
[[vk::binding(2,0)]] RWStructuredBuffer<uint> gSums : register(u2);
struct Params { uint count; };
[[vk::push_constant]] ConstantBuffer<Params> p;
groupshared uint values[256];
[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    uint i=group.x*256+lane;
    uint value=i<p.count?gInput[i]:0;
    values[lane]=value;
    GroupMemoryBarrierWithGroupSync();
    for(uint step=1;step<256;step*=2) {
        uint add=lane>=step?values[lane-step]:0;
        GroupMemoryBarrierWithGroupSync();
        values[lane]+=add;
        GroupMemoryBarrierWithGroupSync();
    }
    if(i<p.count) gOutput[i]=values[lane]-value;
    if(lane==255) gSums[group.x]=values[255];
}
