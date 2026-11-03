struct Projected { float4 centerDepthValid; float4 conicRadiusX; float4 colorOpacity; float4 radiusYLimits; };
[[vk::binding(0,0)]] StructuredBuffer<Projected> gProjected : register(t0);
[[vk::binding(1,0)]] StructuredBuffer<uint2> gKeys : register(t1);
struct Params { float4 viewport; };
[[vk::push_constant]] ConstantBuffer<Params> p;
struct Output { float4 position:SV_Position; nointerpolation uint index:TEXCOORD0; };
[shader("vertex")]
Output main(uint vertex:SV_VertexID,uint instance:SV_InstanceID) {
    Output o;
    o.index=gKeys[instance].y;
    Projected g=gProjected[o.index];
    const float2 corners[6]={float2(-1,-1),float2(1,-1),float2(-1,1),float2(-1,1),float2(1,-1),float2(1,1)};
    float2 pixel=g.centerDepthValid.xy+corners[vertex]*float2(g.conicRadiusX.w,g.radiusYLimits.x);
    float2 uv=(pixel-p.viewport.xy)/p.viewport.zw;
    o.position=g.centerDepthValid.w>0?float4(uv.x*2-1,1-uv.y*2,g.centerDepthValid.z,1):float4(2,2,2,1);
    return o;
}
