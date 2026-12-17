#include "legacy_common.hlsli"

[numthreads(16, 16, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
  const uint2 pixel = dispatch_id.xy;
  if (any(pixel >= Size)) return;
  const float4 source = OutputOriginal.Load(int3(pixel, 0));
  float3 base=source.rgb;
  if(PreMask)base=SrgbEncode(Grade(SrgbDecode(base),PreMask));
  float3 result=ResolvePixel(pixel,base);
  if(PostMask)result=SrgbEncode(Grade(SrgbDecode(result),PostMask));
  Output[VK_OUTPUT_PIXEL(pixel)] = float4(result, source.a);
}
