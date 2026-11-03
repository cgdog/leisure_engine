[shader("fragment")]
float4 main(float4 position:SV_Position,
            nointerpolation float2 center:TEXCOORD0,
            nointerpolation float3 conic:TEXCOORD1,
            nointerpolation float4 colorOpacity:TEXCOORD2,
            nointerpolation float2 alphaLimits:TEXCOORD3):SV_Target {
    float2 d=position.xy-center;
    float power=-0.5*(conic.x*d.x*d.x+2*conic.y*d.x*d.y+conic.z*d.y*d.y);
    float alpha=min(alphaLimits.y,colorOpacity.w*exp(power));
    if(!isfinite(alpha)||alpha<alphaLimits.x) discard;
    return float4(colorOpacity.rgb*alpha,alpha);
}
