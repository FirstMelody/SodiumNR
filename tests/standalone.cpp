#include "../bridge_params.hpp"
#include "../sodium.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
int main(){
 ComPtr<ID3D11Device> d;
 ComPtr<ID3D11DeviceContext> c;
 assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c)));
 ComPtr<IDXGIDevice> dx; assert(SUCCEEDED(d.As(&dx)));
 ComPtr<IDXGIAdapter> a; dx->GetAdapter(&a);
 DXGI_ADAPTER_DESC ad{}; a->GetDesc(&ad);
 printf("GPU %04x:%04x\n",ad.VendorId,ad.DeviceId);
 auto path=std::filesystem::absolute("out/smoke");
 std::filesystem::create_directories(path);
 auto ini=path/"source.ini";
 auto original=std::string("[RenoDX.DLSS5]\nNRDiagnostics=1\nNeuralUplift=0\nNRRuntimePath=missing.dll\nNRModelStyleSensitivity=1.2\nNRShotKey=118\nNRSleepMode=1\n[Other]\nNeuralUplift=1\n");
 std::ofstream(ini)<<original;
 std::filesystem::remove(path/"SodiumNR.ini");
 for(int i=0;i<3;++i){
 auto m=LoadLibraryW(L"out\\SodiumNR.dll"); assert(m);
 #define LOAD(name,ret,...) auto name=(ret(*)(__VA_ARGS__))GetProcAddress(m,"SodiumNR_" #name); assert(name)
 LOAD(Start,int,void*,const wchar_t*,const wchar_t*);
 LOAD(Frame,int);
 LOAD(Probe,int);
 LOAD(Created,int,void*,unsigned,void*);
 LOAD(Releasing,int,void*);
 LOAD(Evaluate,unsigned,void*,void*,void*,unsigned(*)(void*),void*);
 LOAD(Stop,int);
 LOAD(GetApi,const sodium::Api*,unsigned);
 LOAD(BackgroundDelay,unsigned,unsigned,unsigned);
 assert(Start(c.Get(),path.c_str(),ini.c_str()));
 assert(!BackgroundDelay(1,0) && BackgroundDelay(1,0)>500);
 assert(!BackgroundDelay(0,0) && !BackgroundDelay(1,1) && BackgroundDelay(1,1)<=500);
 assert(!Start(c.Get(),path.c_str(),nullptr));
 assert(Probe());
 struct Row {char key[48];float value,stock,low,high;unsigned kind;};
 LOAD(SettingsV1,int,Row*,unsigned,unsigned);
 Row rows[39]{};
 assert(SettingsV1(nullptr,0,0)==39 && SettingsV1(rows,39,0)==39);
 assert(!strcmp(rows[0].key,"NRIntensity"));
 if(i)assert(rows[0].value==.625f);
 const float before=rows[0].value;
 rows[0].value=.25f;
 rows[38].value=2;
 assert(!SettingsV1(rows,39,1) && !SettingsV1(rows,38,1));
 assert(SettingsV1(rows,39,0)==39 && rows[0].value==before);
 for(auto& row:rows){
   assert(row.low<=row.stock && row.stock<=row.high);
   row.value=row.stock;
 }
 rows[0].value=.625f;
 rows[10].value=1;
 rows[11].value=1.25f;
 assert(SettingsV1(rows,39,1)==39 && Frame());
 assert(SettingsV1(rows,39,0)==39 && rows[0].value==.625f &&
        rows[10].value==1 && rows[11].value==1.25f);
 unsigned handle=10;
 renodx::addons::dlss5::bridge::OwnedParameters p;
 D3D11_TEXTURE2D_DESC desc{};
 desc.Width=desc.Height=128;desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
 desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
 desc.BindFlags=D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
 ComPtr<ID3D11Texture2D> color,out;
 assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&color)));
 assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&out)));
 p.Set(NVSDK_NGX_Parameter_Color,static_cast<ID3D11Resource*>(color.Get()));
 p.Set(NVSDK_NGX_Parameter_Output,static_cast<ID3D11Resource*>(out.Get()));
 p.Set(NVSDK_NGX_Parameter_Width,128u);p.Set(NVSDK_NGX_Parameter_Height,128u);
 assert(Created(&handle,NVSDK_NGX_Feature_SuperSampling,&p));
 int n=0;
 auto cb=+[](void* x)->unsigned{++*static_cast<int*>(x);return 1;};
 const auto api=GetApi(1);
 assert(api && !GetApi(2));
 for(unsigned j=0;j<4;j++){
  assert(Frame());
  sodium::Config cfg{j%2,j/2,j/2,.75f};
  assert(api->submit(&cfg,16));
  assert(Evaluate(c.Get(),&handle,&p,cb,&n)==1);
  sodium::Status s{};
  assert(api->read(&s,sizeof(s)) && s.committed==s.requested && s.applied==cfg && !s.delivered);
 }
 assert(n==4 && Releasing(&handle));
 assert(Stop() && Stop());
 auto read=[](auto file){std::ifstream f(file); return std::string(std::istreambuf_iterator<char>(f),{});};
 assert(read(ini)==original);
 auto saved=read(path/"SodiumNR.ini");
 assert(saved.find("NRModelStyleSensitivity=1.2")!=saved.npos &&
        saved.find("NRScreenshotKey=118")!=saved.npos && saved.find("NRResolutionScale=0.750000")!=saved.npos);
 assert(!GetModuleHandleW(L"ReShade64.dll") && !GetModuleHandleW(L"ReShade.dll"));
 assert(FreeLibrary(m) && !GetModuleHandleW(L"SodiumNR.dll"));
 }
 puts("hardware DX11, 12 forwards and three DLL unloads passed");
}
