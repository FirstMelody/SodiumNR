// Perceptual HDR proxy. Gamut limits are generated at build time from
// the Oklab and Rec.709/2020 transforms, indexed at half-degree intervals.
#include "gamut.hlsli"

float3 RgbToLms(float3 v) {
  return mul(float3x3(.4122214708,.5363325363,.0514459929,
                     .2119034982,.6806995451,.1073969566,
                     .0883024619,.2817188376,.6299787005),v);
}
float3 LmsToRgb(float3 v) {
  return mul(float3x3(4.0767416621,-3.3077115913,.2309699292,
                     -1.2684380046,2.6097574011,-.3413193965,
                     -.0041960863,-.7034186147,1.707614701),v);
}
float3 LmsToLab(float3 v) {
  return mul(float3x3(.2104542553,.7936177850,-.0040720468,
                      1.9779984951,-2.428592205,.4505937099,
                      .0259040371,.7827717662,-.808675766), sign(v)*pow(abs(v),1.0/3));
}
float3 LabToRoot(float3 v) {
  return mul(float3x3(1,.3963377774,.2158037573,
                      1,-.1055613458,-.0638541728,
                      1,-.0894841775,-1.291485548),v);
}
float3 Cube(float3 v) { return v*v*v; }

// Intersect the chroma ray with the RGB cube. The dark edge is linear
// in Lab. Refine the upper half twice with Halley's method.
float Boundary(float anchor, float3 dir, float c, float2 cusp) {
  float side = c*(cusp.x-anchor) - dir.x*cusp.y;
  float t = side >= 0 ? anchor*cusp.y/(c*cusp.x-dir.x*cusp.y)
                       : (anchor-1)*cusp.y/(c*(cusp.x-1)-dir.x*cusp.y);
  if (!(t > 0 && t < 1e30)) return 1e30;
  if (side < 0) {
    float3 d = LabToRoot(dir);
    [unroll] for (uint i=0; i<2; ++i) {
      float3 v = anchor+t*d;
      float3 f = LmsToRgb(Cube(v))-1;
      float3 df = LmsToRgb(3*(d*(v*v)));
      float3 ddf = LmsToRgb(6*(v*(d*d)));
      float3 u = df/(df*df-.5*f*ddf);
      float3 delta = u>=0 ? -f*u : 1e30;
      float stepSize = min(delta.r,min(delta.g,delta.b));
      if(stepSize<5e29) t+=stepSize;
    }
  }
  return t;
}

float3 PerceptualProxy(float3 rgb) {
  const float3 yWeights=float3(.212639006,.715168679,.072192315);
  float y=dot(yWeights,rgb);
  if (!(y>0)) return 0;
  float mapped=y, slope=1;
  if(y>.75) {
    float k=4*(y-.75);
    float fourth=(k*k)*(k*k);
    mapped=.75+.25*(k>1 ? pow(1+1/fourth,-.25) : k/pow(1+fourth,.25));
    slope=k>1000 ? 0 : pow(1+fourth,-1.25);
  }
  float3 lms=RgbToLms(rgb*(mapped/y));
  float response=pow(clamp(y*slope/mapped,.1,1.),.8552);
  float saturation=3.3892*response/(1+2.3892*response);
  if(saturation<1) {
    float3 lab=LmsToLab(lms);
    lab.yz*=saturation;
    float3 adjusted=Cube(LabToRoot(lab));
    float lum=dot(yWeights,LmsToRgb(adjusted));
    if(lum>0) lms=adjusted*(mapped/lum);
  }
  float3 p=LmsToLab(lms);
  float c=length(p.yz);
  if(p.x>0 && c>1e-6*p.x) {
    float h=atan2(p.z,p.y)*(360./3.14159265359);
    uint i=uint(floor(h<0?h+720:h))%720;
    float4 limits=lerp(Gamut[i],Gamut[(i+1)%720],frac(h));
    float l=min(p.x,limits.x), scale=1.35*limits.y;
    float anchor=min(.99999,l+scale*(p.x-l)/(scale+c));
    float3 dir=float3(p.x-anchor,p.yz);
    float edge=Boundary(anchor,dir,c,limits.xy);
    float radius=1/edge;
    if(edge>0 && edge<5e29 && radius>.8) {
      float limit=Encoding==4 ? limits.w : limits.z;
      float denom=c-limit*dir.x;
      float maxRadius=denom>0 ? limit*anchor/denom/edge : 1e30;
      float compressed=radius;
      if(maxRadius>1) {
        float q=.2/(maxRadius-.8);
        float w=.2/sqrt(max(1e-20,1-q*q));
        float excess=radius-.8;
        float r=min(excess,w)/max(excess,w);
        compressed=.8+min(excess,w)/sqrt(1+r*r);
      }
      lms=Cube(LabToRoot(float3(anchor,0,0)+dir*(min(compressed,1.)/radius)));
    }
  }
  return saturate(LmsToRgb(lms));
}
