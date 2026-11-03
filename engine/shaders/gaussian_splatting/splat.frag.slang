struct Projected { float4 centerDepthValid; float4 conicRadiusX; float4 colorOpacity; float4 radiusYLimits; };
[[vk::binding(0,0)]] StructuredBuffer<Projected> gProjected : register(t0);
[shader("fragment")]
float4 main(float4 position:SV_Position,nointerpolation uint index:TEXCOORD0):SV_Target {
    Projected g=gProjected[index];
    float2 d=position.xy-g.centerDepthValid.xy;
    float power=-0.5*(g.conicRadiusX.x*d.x*d.x+2*g.conicRadiusX.y*d.x*d.y+g.conicRadiusX.z*d.y*d.y);
    float alpha=min(g.radiusYLimits.z,g.colorOpacity.w*exp(power));
    if(!isfinite(alpha)||alpha<g.radiusYLimits.y) discard;
    return float4(g.colorOpacity.rgb*alpha,alpha);
}
