#include "../bridge_params.hpp"
#include "../sodium.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
int wmain(int argc,wchar_t** argv){
 // smoke.cmd <absolute model DLL> --codecs runs real inference on synthetic frames.
 const bool codecs=argc==3 && std::wstring_view(argv[2])==L"--codecs";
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
 if(codecs)original="[RenoDX.DLSS5]\nNRDiagnostics=1\nNeuralUplift=0\nNRRuntimePath=missing.dll\nNRSleepMode=1\n";
 if(argc==2 || codecs){
  std::filesystem::path runtime(argv[1]);
  assert(runtime.is_absolute() && std::filesystem::exists(runtime));
  auto utf8=runtime.u8string();
  original.replace(original.find("missing.dll"),11,(const char*)utf8.c_str());
 }
 std::ofstream(ini)<<original;
 std::filesystem::remove(path/"SodiumNR.ini");
 for(int i=0;i<3;++i){
 auto m=LoadLibraryW(L"out\\SodiumNR.dll"); assert(m);
 #define LOAD(name,ret,...) auto name=(ret(*)(__VA_ARGS__))GetProcAddress(m,"SodiumNR_" #name); assert(name)
 LOAD(Start,int,void*,const wchar_t*,const wchar_t*);
 LOAD(Frame,int);
 LOAD(SetBudgetWidth,void,unsigned);
 LOAD(BeginEvaluation,int);
 LOAD(Probe,int);
 LOAD(Created,int,void*,unsigned,void*);
 LOAD(Releasing,int,void*);
 LOAD(Evaluate,unsigned,void*,void*,void*,unsigned(*)(void*),void*);
 LOAD(Stop,int);
 LOAD(ModelState,int);
 LOAD(GetApi,const sodium::Api*,unsigned);
 LOAD(BackgroundDelay,unsigned,unsigned,unsigned);
 assert(Start(c.Get(),path.c_str(),ini.c_str()));
 assert(!BackgroundDelay(1,0) && BackgroundDelay(1,0)>500);
 assert(!BackgroundDelay(0,0) && !BackgroundDelay(1,1) && BackgroundDelay(1,1)<=500);
 assert(!Start(c.Get(),path.c_str(),nullptr));
 if(!i)assert(!BeginEvaluation());
 assert(Probe());
 struct Row {char key[48];float value,stock,low,high;unsigned kind;};
 LOAD(SettingsV1,int,Row*,unsigned,unsigned);
 constexpr unsigned count=146;
 Row rows[count]{};
 assert(SettingsV1(nullptr,0,0)==count && SettingsV1(rows,count,0)==count);
 assert(!strcmp(rows[107].key,"NRCodecMode") && rows[107].value==(i?5:2));
 assert(!strcmp(rows[108].key,"NRSourceEncoding") && rows[108].value==(i?4:0));
 assert(SettingsV1(rows,109,0)==109 && SettingsV1(rows,107,0)==107 && SettingsV1(rows,102,0)==102);
 assert(rows[6].high==2 && rows[48].high==2 && rows[58].high==2 && rows[68].high==2);
 assert(!strcmp(rows[109].key,"NRMVecScaleX") && !strcmp(rows[110].key,"NRMVecScaleY"));
 assert(!strcmp(rows[123].key,"NRLayerExposure") && !strcmp(rows[145].key,"NRModelArchetype"));
 if(i)assert(rows[6].value==1.04f && rows[109].value==.746f && rows[110].value==-.8f && rows[123].value==.25f);
 if(codecs){
   LOAD(PresentGame,int,void*,void*);
   const auto log=path/"SodiumNR.log";
   const auto offset=std::filesystem::file_size(log);
   unsigned handle=10;
   renodx::addons::dlss5::bridge::OwnedParameters p;
   D3D11_TEXTURE2D_DESC desc{};
   desc.Width=640;desc.Height=384;desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
   desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
   desc.BindFlags=D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
   ComPtr<ID3D11Texture2D> color,out;
   assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&color)));
   assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&out)));
   p.Set(NVSDK_NGX_Parameter_Color,static_cast<ID3D11Resource*>(color.Get()));
   p.Set(NVSDK_NGX_Parameter_Output,static_cast<ID3D11Resource*>(out.Get()));
   p.Set(NVSDK_NGX_Parameter_Width,640u);p.Set(NVSDK_NGX_Parameter_Height,384u);


   auto fill=[&](ID3D11Texture2D* tex,float value){
      ComPtr<ID3D11UnorderedAccessView> uav;
      assert(SUCCEEDED(d->CreateUnorderedAccessView(tex,nullptr,&uav)));
      const float v[]={value,.55f*value,.2f*value,1};
      c->ClearUnorderedAccessViewFloat(uav.Get(),v);
   };
   fill(color.Get(),.4f);fill(out.Get(),.5f);
   ComPtr<ID3D11Texture2D> mv,depth;
   desc.Format=DXGI_FORMAT_R16G16_FLOAT;assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&mv)));fill(mv.Get(),0.f);
   desc.Format=DXGI_FORMAT_R32_FLOAT;assert(SUCCEEDED(d->CreateTexture2D(&desc,nullptr,&depth)));fill(depth.Get(),.8f);
   p.Set(NVSDK_NGX_Parameter_MotionVectors,static_cast<ID3D11Resource*>(mv.Get()));
   p.Set(NVSDK_NGX_Parameter_Depth,static_cast<ID3D11Resource*>(depth.Get()));
   p.Set(NVSDK_NGX_Parameter_OutWidth,640u);p.Set(NVSDK_NGX_Parameter_OutHeight,384u);
   p.Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, int(NVSDK_NGX_DLSS_Feature_Flags_IsHDR|NVSDK_NGX_DLSS_Feature_Flags_MVLowRes));
   p.Set(NVSDK_NGX_Parameter_MV_Scale_X,640.f);p.Set(NVSDK_NGX_Parameter_MV_Scale_Y,384.f);
   p.Set(NVSDK_NGX_Parameter_Jitter_Offset_X,.125f);p.Set(NVSDK_NGX_Parameter_Jitter_Offset_Y,-.2f);
   assert(Created(&handle,NVSDK_NGX_Feature_SuperSampling,&p));
   int n=0;
   auto cb=+[](void* x)->unsigned{++*static_cast<int*>(x);return 1;};
   auto api=GetApi(1);
   int failures=0;
   const std::pair<int,int> variants[]={{2,0},{4,0},{5,0},{5,4},{5,5},{5,1},{5,3},{2,0}};
   p.Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width,512u);
   p.Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height,306u);
   p.Set(NVSDK_NGX_Parameter_MV_Scale_Y,-384.f);
   for(unsigned before:{1u,0u,2u}){
      sodium::Config cfg{1,before,1,1.f};assert(api->submit(&cfg,16));
      for(auto [mode,encoding]:variants){

        rows[123].value=mode==5?.25f:0.f;
        rows[124].value=float(encoding%2);
        rows[107].value=float(mode);
        rows[108].value=float(encoding);
        assert(SettingsV1(rows,count,1)==count);
        sodium::Status s{};api->read(&s,sizeof(s));auto previous=s.delivered;
        for(int k=0;k<16;k++){
          fill(out.Get(),.5f);
          assert(BeginEvaluation());
          assert(Evaluate(c.Get(),&handle,&p,cb,&n)==1);
          if(before==2){
            PresentGame(nullptr,out.Get());
            assert(!PresentGame(nullptr,out.Get()));
          }
          c->Flush();Sleep(20);
          api->read(&s,sizeof(s));
          if(s.delivered>=previous+3)break;
        }
        printf("pre=%u mode=%d encoding=%d delivered=%llu skipped=%llu size=%ux%u removed=%x\n",before,mode,int(rows[108].value),s.delivered-previous,s.skipped,s.workW,s.workH,d->GetDeviceRemovedReason());fflush(stdout);
        if(s.delivered<previous+3 || s.workW!=512 || s.workH!=306 || FAILED(d->GetDeviceRemovedReason()))++failures;
      }
      for(unsigned limit:{384u,0u}){
        SetBudgetWidth(limit);
        sodium::Status status{};
        for(int k=0;k<(limit?16:50);k++){
          fill(out.Get(),.5f);
          assert(BeginEvaluation() && Evaluate(c.Get(),&handle,&p,cb,&n)==1);
          if(before==2)PresentGame(nullptr,out.Get());
          c->Flush();Sleep(20);
          assert(api->read(&status,sizeof(status)));
          if(status.workW==(limit?384u:512u))break;
        }
        printf("budget path=%u limit=%u work=%ux%u target=%ux%u\n",before,limit,status.workW,status.workH,status.targetW,status.targetH);
        if(status.workW!=(limit?384u:512u)||status.workH!=(limit?230u:306u)||status.desired!=cfg)++failures;
      }
   }
   // Check the actual FP16 surface, not just successful evaluation counts.
   D3D11_TEXTURE2D_DESC readDesc{};out->GetDesc(&readDesc);
   readDesc.Usage=D3D11_USAGE_STAGING;readDesc.BindFlags=0;readDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
   ComPtr<ID3D11Texture2D> readback;
   assert(SUCCEEDED(d->CreateTexture2D(&readDesc,nullptr,&readback)));
   sodium::Config cfg{1,0,1,1.f};assert(api->submit(&cfg,16));
   rows[107].value=5;rows[108].value=2;
   for(int stage=0;stage<2;stage++){
      rows[124].value=float(stage);
      unsigned red[2]{};
      for(int j=0;j<2;j++){
        rows[123].value=j?1.f:-1.f;
        assert(SettingsV1(rows,count,1)==count);
        sodium::Status s{};api->read(&s,sizeof(s));auto previous=s.delivered;
        for(int k=0;k<16 && s.delivered<previous+3;k++){
          fill(out.Get(),.5f);
          assert(BeginEvaluation() && Evaluate(c.Get(),&handle,&p,cb,&n)==1);
          c->Flush();Sleep(20);api->read(&s,sizeof(s));
        }
        assert(s.delivered>=previous+3);
        c->CopyResource(readback.Get(),out.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        assert(SUCCEEDED(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map)));
        auto pixel=(unsigned short*)((char*)map.pData+192*map.RowPitch+320*8);
        red[j]=pixel[0];assert(pixel[3]==0x3c00);
        c->Unmap(readback.Get(),0);
      }
      printf("grade stage=%d FP16 red=%04x/%04x\n",stage,red[0],red[1]);
      if(red[0]>=red[1] || red[1]>=0x7c00)++failures;
   }
   for(float scale:{1.f,512.f,.746f}){
      p.Set(NVSDK_NGX_Parameter_MV_Scale_X,scale);
      p.Set(NVSDK_NGX_Parameter_MV_Scale_Y,scale==512.f?-306.f:-1.f);
      assert(BeginEvaluation() && Evaluate(c.Get(),&handle,&p,cb,&n)==1);
      c->Flush();Sleep(25);
   }
   LOAD(TrimDisabled,int);
   LOAD(MemoryV1,int,uint64_t*,unsigned);
   uint64_t stats[8]{};
   assert(!MemoryV1(stats,7) && !TrimDisabled());
   for(int pass=0;pass<3;pass++){
     assert(MemoryV1(stats,8) && stats[0] && stats[1]);
     cfg.enabled=0;
     assert(api->submit(&cfg,16));
     // No further NGX calls after changing the game's SR route.
     int trimmed=0;
     for(int i=0;i<100 && !trimmed;i++){trimmed=TrimDisabled();Sleep(10);}
     assert(trimmed==1 && TrimDisabled()==1 && MemoryV1(stats,8));
     for(auto value:stats)assert(!value);
     cfg.enabled=1;
     assert(api->submit(&cfg,16) && !TrimDisabled());
     sodium::Status s{};api->read(&s,sizeof(s));auto previous=s.delivered;
     for(int i=0;i<30 && s.delivered==previous;i++){
       assert(BeginEvaluation() && Evaluate(c.Get(),&handle,&p,cb,&n)==1);
       c->Flush();Sleep(20);api->read(&s,sizeof(s));
     }
     assert(s.delivered>previous);
   }
   puts("PASS disabled trim, idle resource accounting and real inference restart");
   assert(Releasing(&handle));assert(Stop());assert(FreeLibrary(m));
   std::ifstream capture(log,std::ios::binary);
   capture.seekg(offset);
   std::string trace(std::istreambuf_iterator<char>(capture),{});
   for(auto expected:{"window=512x306 of 640x384 scale=512,-306 (display->render)",
                      "scale=1,-1 (game)","scale=512,-306 (game)","scale=0.746,-1 (game)"}){
     if(trace.find(expected)==std::string::npos){printf("Missing guide %s\n",expected);++failures;}
   }
   return failures;
 }
 assert(!strcmp(rows[2].key,"NRStyle") && rows[2].stock==1 && rows[2].value==(i==0?1:i==1?0:2));
 assert(!strcmp(rows[45].key,"NRPass2Style") && rows[45].stock==0);
 assert(!strcmp(rows[102].key,"NRSdrBlackRestore") && rows[102].stock==3 && rows[102].value==(i?2:3));
 assert(!strcmp(rows[103].key,"NRDisplayPedestal") && rows[103].value==(i?3:0));
 assert(!strcmp(rows[104].key,"NRPQCalibration") && rows[104].stock==2.5375f && rows[104].value==(i?1.f:2.5375f));
 assert(!strcmp(rows[31].key,"NRTransferMode") && rows[31].value==(i?1:0));
 assert(!strcmp(rows[0].key,"NRIntensity"));
 if(i)assert(rows[0].value==.625f && rows[39].value==3 && rows[71].value==(argc==2?1.2f:.5f));
 const float before=rows[0].value;
 rows[0].value=.25f;
 rows[38].value=2;
 assert(!SettingsV1(rows,count,1) && !SettingsV1(rows,38,1));
 assert(SettingsV1(rows,count,0)==count && rows[0].value==before);
 for(auto& row:rows){
   assert(row.low<=row.stock && row.stock<=row.high);
   row.value=row.stock;
 }
 rows[6].value=1.04f;
 rows[109].value=.746f;rows[110].value=-.8f;
 rows[123].value=.25f;
 rows[0].value=.625f;
 assert(!strcmp(rows[39].key,"NRPasses") && !strcmp(rows[71].key,"NRModelStyleSensitivity"));
 rows[39].value=3;
 rows[41].value=.75f;
 rows[71].value=argc==2?1.2f:.5f;
 rows[10].value=1;
 rows[11].value=1.25f;
 rows[2].value=i==0?0:2;
 rows[31].value=1;
 rows[102].value=4;
 assert(!SettingsV1(rows,count,1));
 rows[102].value=2;
 rows[103].value=3;
 rows[104].value=1;
 rows[107].value=5;
 rows[108].value=6;
 assert(!SettingsV1(rows,count,1));
 rows[108].value=4;
 assert(SettingsV1(rows,count,1)==count);
 assert(SettingsV1(rows,107,0)==107 && SettingsV1(rows,107,1)==107);
 // A legacy writer must preserve even pending HDR/SDR changes.
 assert(SettingsV1(rows,102,0)==102 && SettingsV1(rows,102,1)==102 && Frame());
 assert(SettingsV1(rows,count,0)==count && rows[0].value==.625f &&
        rows[107].value==5 && rows[108].value==4 && rows[102].value==2 && rows[103].value==3 && rows[104].value==1 &&
        rows[10].value==1 && rows[11].value==1.25f && rows[39].value==3 && rows[41].value==.75f && rows[71].value==(argc==2?1.2f:.5f));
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
  if(j!=0)assert(BeginEvaluation());
  assert(Evaluate(c.Get(),&handle,&p,cb,&n)==1);
  sodium::Status s{};
  assert(api->read(&s,sizeof(s)) && s.committed==s.requested && s.applied==cfg && !s.delivered);
  assert(BeginEvaluation()==int(cfg.enabled));
 }
 if(argc==2 && i>0){
   printf("model state %d\n",ModelState());
   // No guides were submitted so the loader may deliberately retain
   // the uninitialized vendor module. A new owner must not edit it.
   assert(ModelState()==-1);
 }
 if(argc==2 && i==0)assert(ModelState()==2);
 assert(n==4 && Releasing(&handle));
 assert(Stop() && Stop());
 if(argc==2){
   auto vendor=GetModuleHandleW(L"nvngx_dlssnr.dll");
   if(vendor){
     auto res=FindResourceW(vendor,L"WEIGHTS_HT",MAKEINTRESOURCEW(10));
     auto bytes=(unsigned char*)LockResource(LoadResource(vendor,res));
     assert(bytes && bytes[8291]==0x81 && bytes[8292]==0xad);
   }
 }
 auto read=[](auto file){std::ifstream f(file); return std::string(std::istreambuf_iterator<char>(f),{});};
 assert(read(ini)==original);
 auto saved=read(path/"SodiumNR.ini");
 assert(saved.find(argc==2?"NRModelStyleSensitivity=1.200000":"NRModelStyleSensitivity=0.500000")!=saved.npos &&
        saved.find("NRScreenshotKey=118")!=saved.npos && saved.find("NRResolutionScale=0.750000")!=saved.npos);
 assert(!GetModuleHandleW(L"ReShade64.dll") && !GetModuleHandleW(L"ReShade.dll"));
 assert(FreeLibrary(m) && !GetModuleHandleW(L"SodiumNR.dll"));
 }
 puts("hardware DX11, 12 forwards and three DLL unloads passed");
}
