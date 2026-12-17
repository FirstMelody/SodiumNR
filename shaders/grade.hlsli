// Exposure is in stops. Other axes are signed adjustments around zero.
// Keep unclipped scene-linear light and preserve alpha outside the grade.
#ifdef RENODX_VULKAN
#define PreMask 0u
#define PostMask 0u
float3 Grade(float3 c,uint mask){return c;}
#else
float3 Grade(float3 c,uint mask) {
  [branch] if (!mask) return c;
  float4 a = ToneA * float4(mask&1u,(mask>>1)&1u,(mask>>2)&1u,(mask>>3)&1u);
  float4 b = ToneB * float4((mask>>4)&1u,(mask>>5)&1u,(mask>>6)&1u,(mask>>7)&1u);
  float2 s = ToneC * float2((mask>>8)&1u,(mask>>9)&1u);
  float3 v = c * exp2(a.x + float3(a.y+.25*a.z,-.5*a.z,-a.y+.25*a.z));
  const float3 luma=float3(.2126,.7152,.0722);
  float y=max(dot(v,luma),0);
  float mid=y/(y+.18);
  float hi=smoothstep(.18,1,y);
  float lo=1-smoothstep(.0,.18,y);
  float stops=a.w*(2*mid-1)+b.x*hi+b.y*(1-mid)+b.z*hi*hi+b.w*lo;
  v*=exp2(stops);
  float mx=max(v.x,max(v.y,v.z)),mn=min(v.x,min(v.y,v.z));
  float muted=1-saturate((mx-mn)/max(mx,.001));
  v=lerp(dot(v,luma).xxx,v,max(0,1+s.y+s.x*muted));
  return all(isfinite(v))?clamp(v,-65504,65504):c;
}
#endif
