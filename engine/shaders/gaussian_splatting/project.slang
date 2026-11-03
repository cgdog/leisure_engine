struct Geometry { float4 centerOpacity; float4 covariance0; float4 covariance1; };
struct Projected { float4 centerDepthValid; float4 conicRadiusX; float4 colorOpacity; float4 radiusYLimits; };
[[vk::binding(0,0)]] StructuredBuffer<Geometry> gGeometry : register(t0);
[[vk::binding(1,0)]] StructuredBuffer<float> gSH : register(t1);
[[vk::binding(2,0)]] RWStructuredBuffer<Projected> gProjected : register(u2);
[[vk::binding(3,0)]] RWStructuredBuffer<uint2> gKeys : register(u3);
struct Params {
    float4x4 modelView;
    float4x4 projection;
    float4 sourceRow0;
    float4 sourceRow1;
    float4 sourceRow2;
    float4 cameraLocal;
    float4 viewport;
    float4 tint;
    float4 quality;
    uint count;
    uint outputOffset;
    uint shStride;
    uint degree;
};
[[vk::push_constant]] ConstantBuffer<Params> p;

float3 coefficient(uint base, uint k) { return float3(gSH[base+k*3],gSH[base+k*3+1],gSH[base+k*3+2]); }
float3 evaluateSH(uint base, float3 d, uint degree) {
    float x=d.x, y=d.y, z=d.z;
    float3 c=0.28209479177387814*coefficient(base,0);
    if(degree>=1) c+=0.4886025119029199*(-y*coefficient(base,1)+z*coefficient(base,2)-x*coefficient(base,3));
    if(degree>=2) {
        c+=1.0925484305920792*(x*y*coefficient(base,4)-y*z*coefficient(base,5)-x*z*coefficient(base,7));
        c+=0.31539156525252005*(2*z*z-x*x-y*y)*coefficient(base,6);
        c+=0.5462742152960396*(x*x-y*y)*coefficient(base,8);
    }
    if(degree>=3) {
        c+=-0.5900435899266435*y*(3*x*x-y*y)*coefficient(base,9);
        c+=2.890611442640554*x*y*z*coefficient(base,10);
        c+=-0.4570457994644658*y*(4*z*z-x*x-y*y)*coefficient(base,11);
        c+=0.3731763325901154*z*(2*z*z-3*x*x-3*y*y)*coefficient(base,12);
        c+=-0.4570457994644658*x*(4*z*z-x*x-y*y)*coefficient(base,13);
        c+=1.445305721320277*z*(x*x-y*y)*coefficient(base,14);
        c+=-0.5900435899266435*x*(x*x-3*y*y)*coefficient(base,15);
    }
    return max(c+0.5,0.0);
}
float3 decodeSRGB(float3 c) { return select(c<=0.04045,c/12.92,pow((c+0.055)/1.055,2.4)); }

[shader("compute")]
[numthreads(256,1,1)]
void main(uint3 tid:SV_DispatchThreadID) {
    uint i=tid.x;
    if(i>=p.count) return;
    uint dst=p.outputOffset+i;
    Projected result=(Projected)0;
    gProjected[dst]=result;
    gKeys[dst]=uint2(0xffffffff,dst);
    Geometry g=gGeometry[i];
    float4 v=mul(p.modelView,float4(g.centerOpacity.xyz,1));
    float4 clip=mul(p.projection,v);
    if(!all(isfinite(clip)) || clip.w<=1e-6 || v.z>=0 || clip.z<0 || clip.z>clip.w) return;
    float alpha=saturate(g.centerOpacity.w*p.tint.w);
    if(alpha<=p.quality.y) return;
    float3x3 covariance=float3x3(g.covariance0.x,g.covariance0.y,g.covariance0.z,
        g.covariance0.y,g.covariance0.w,g.covariance1.x,
        g.covariance0.z,g.covariance1.x,g.covariance1.y);
    float3x3 a=(float3x3)p.modelView;
    float3x3 cv=mul(mul(a,covariance),transpose(a));
    float3 jx=0.5*p.viewport.z*(p.projection[0].xyz*clip.w-clip.x*p.projection[3].xyz)/(clip.w*clip.w);
    float3 jy=-0.5*p.viewport.w*(p.projection[1].xyz*clip.w-clip.y*p.projection[3].xyz)/(clip.w*clip.w);
    float xx=dot(jx,mul(cv,jx))+p.quality.x;
    float xy=dot(jx,mul(cv,jy));
    float yy=dot(jy,mul(cv,jy))+p.quality.x;
    float det=xx*yy-xy*xy;
    if(!isfinite(det) || det<=1e-12 || xx<=0 || yy<=0) return;
    float k=sqrt(2*log(alpha/p.quality.y));
    float2 radius=ceil(k*sqrt(float2(xx,yy)))+1;
    if(!all(isfinite(radius)) || any(radius>p.quality.w)) return;
    float2 center=p.viewport.xy+float2(clip.x/clip.w+1,1-clip.y/clip.w)*p.viewport.zw*0.5;
    if(any(center+radius<p.viewport.xy) || any(center-radius>p.viewport.xy+p.viewport.zw)) return;
    float3 d=g.centerOpacity.xyz-p.cameraLocal.xyz;
    d=dot(d,d)>1e-20?normalize(d):float3(0,0,1);
    d=float3(dot(p.sourceRow0.xyz,d),dot(p.sourceRow1.xyz,d),dot(p.sourceRow2.xyz,d));
    float3 color=evaluateSH(i*p.shStride,d,p.degree&3);
    if((p.degree&4)==0) color=decodeSRGB(color);
    color*=p.tint.xyz;
    if(!all(isfinite(color))) return;
    result.centerDepthValid=float4(center,clip.z/clip.w,1);
    result.conicRadiusX=float4(yy/det,-xy/det,xx/det,radius.x);
    result.colorOpacity=float4(color,alpha);
    result.radiusYLimits=float4(radius.y,p.quality.y,p.quality.z,0);
    gProjected[dst]=result;
    gKeys[dst]=uint2(~asuint(-v.z),dst);
}
