#define DEBUG_LEVEL_0
#define SODIUM_STANDALONE 1
#include <windows.h>
#include <atomic>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <charconv>
#include <mutex>
#include <thread>
#include <map>
#include <string>
#include <cmath>
#include <cstring>
namespace sodium { struct Config; }
namespace host {
int submitLocked(const sodium::Config& c);
namespace fs=std::filesystem;
inline fs::path base,runtime;
inline std::thread worker;
inline std::mutex logs;
inline bool diagnostics=false;
inline std::map<std::string,std::string> profile;
template<class T> void log(T level,const char* msg) {
  // Keep the first few actual frame contracts for reload diagnostics.
  // Game handles and the per-second GPU counters stay in verbose mode.
  if(!diagnostics && int(level)>2) {
    static std::atomic_uint contracts{};
    std::string_view line(msg ? msg : "");
    if((!line.starts_with("DLSS5 Generic: frame contract ") &&
        !line.starts_with("DLSS5 Generic: NR guide contract:")) ||
       contracts.fetch_add(1,std::memory_order_relaxed)>=8) return;
  }
  std::lock_guard guard(logs);
  std::ofstream(base/"SodiumNR.log",std::ios::app)<<GetTickCount64()<<" "<<msg<<'\n';
}
inline bool get(void*,const char*,const char* key,char* buf,size_t* n) {
  auto it=profile.find(key);
  if(it==profile.end() || !buf || *n<=it->second.size()) return false;
  *n=it->second.size();
  memcpy(buf,it->second.c_str(),*n+1); return true;
}
template<class T> bool get(void*,const char*,const char* key,T& value) {
  auto it=profile.find(key);
  if(it==profile.end()) return false;
  auto& s=it->second;
  std::conditional_t<std::is_same_v<T,bool>,int,T> x{};
  auto end=s.data()+s.size();
  auto r=std::from_chars(s.data(),end,x);
  if(r.ec!=std::errc{} || r.ptr!=end || !std::isfinite(double(x))) return false;
  value=T(x); return true;
}
// Upstream automatic migrations never write to the user's source INI.
template<class... T> void set(T&&...) {}
void load(fs::path file,std::string section) {
  std::ifstream f(file);
  if(!f) throw std::runtime_error("profile unreadable");
  bool active=false;
  for(std::string line;std::getline(f,line);) {
    if(line.starts_with("\xef\xbb\xbf")) line.erase(0,3);
    if(line.starts_with("[")) active=line==section;
    auto i=line.find('=');
    if(active && i!=line.npos && i>0 && line.size()<4096)
      profile[line.substr(0,i)]=line.substr(i+1);
  }
}
}
#include "model_axes.h"
namespace host {
std::atomic_uint32_t passes{1};
std::atomic<float> grade[10]{},axisMin{-2.f},axisMax{2.f};
std::atomic_uint32_t gradeStage[10]{},archetype{1};
uint64_t freshCapture=0;
void loadExtras();
std::atomic<float> model[axes::count]{};
axes::Values initial=axes::stock();
axes::Directions directions{};
bool has_directions=false;
int model_state=0;
void load_model(){
  initial=axes::stock();
  for(unsigned i=0;i<axes::count;i++){
    auto name=std::string("NRModel")+axes::names[i];
    float value=initial[i];
    if(get(nullptr,nullptr,name.c_str(),value) && value>=-1024.f && value<=1024.f)
      initial[i]=value;
    model[i]=initial[i];
  }
  std::ifstream input(base/"directions.bin",std::ios::binary);
  has_directions=bool(input.read((char*)&directions,sizeof directions));
  for(auto& row:directions)for(auto v:row)if(!std::isfinite(v)||std::abs(v)>1)has_directions=false;
  model_state=initial==axes::stock()?0:1;
}
void apply_model(HMODULE module,const std::string& sha,bool exclusive);
void restore_model(HMODULE module);
}
#include "out/core/dlssnr.hpp"
namespace nr=renodx::addons::dlss5::internal;
namespace ss=renodx::addons::dlss5::screenshot;
namespace st=renodx::addons::dlss5::stages;
namespace host {
std::mutex lifecycle;
ID3D11DeviceContext* context=nullptr;
bool active=false;
unsigned sleep_mode=0, offline_passes=250;
bool prefer_fg=false, nonblocking=false;
ULONGLONG next_frame=0;
HMODULE module;
bool save(const decltype(profile)& values) {
  auto temp=base/"SodiumNR.tmp";
  std::ofstream f(temp);
  f<<"[SodiumNR]\n";
  for(auto& [k,v]:values) f<<k<<"="<<v<<"\n";
  f.close();
  return f && MoveFileExW(temp.c_str(),(base/"SodiumNR.ini").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
#include "model_resource.h"
void configure(decltype(profile)& profile,sodium::Config c) {
  profile["NeuralUplift"]=std::to_string(c.enabled);
  profile["NRHookPoint"]=std::to_string(c.before);
  profile["NRFollowInputRes"]=std::to_string(c.follow);
  profile["NRResolutionScale"]=std::to_string(c.scale);
  auto n=profile["NRPasses"];
  profile["NRRenderPasses"]=c.before==1?n:"0";
  profile["NRUpscaledPasses"]=c.before?"0":n;
  profile["NRPresentPasses"]=c.before==2?n:"0";
}
// Under lifecycle, not the driver-facing sodium::gate. A game process may
// exit without ever calling Stop. Persist accepted intent before the first
// evaluation, including when disabling NR leaves no more evaluations.
bool persist(decltype(profile)& updated,sodium::Config c) {
  configure(updated,c);
  if(updated==profile)return true;
  if(!save(updated)){
    log(1,"SodiumNR.ini write failed; keeping previous settings");
    return false;
  }
  profile.swap(updated);
  return true;
}
int submitLocked(const sodium::Config& c) {
  if(!active || !sodium::valid(c))return 0;
  auto updated=profile;
  if(!persist(updated,c))return 0;
  return sodium::submit(&c,sizeof(c));
}
int submitConfig(const sodium::Config* c,unsigned size) try {
  if(!c || size!=sizeof(*c))return 0;
  std::lock_guard guard(lifecycle);
  return submitLocked(*c);
} catch(...) {return 0;}
const sodium::Api control{sizeof(sodium::Api),1,sodium::read,submitConfig};
}
#define API extern "C" __declspec(dllexport)
BOOL WINAPI DllMain(HMODULE m,DWORD why,LPVOID) {
  if(why==DLL_PROCESS_ATTACH) host::module=m;
  return TRUE;
}
API const sodium::Api* SodiumNR_GetApi(unsigned version) {return version==1?&host::control:nullptr;}
API void SodiumNR_SetBudgetWidth(unsigned width) {
  nr::nr_budget_width.store(width ? std::clamp(width, 320u, 16384u) : 0u, std::memory_order_relaxed);
}
API int SodiumNR_Start(ID3D11DeviceContext* ctx,const wchar_t* folder,const wchar_t* source) try {
  using namespace host;
  std::lock_guard guard(lifecycle);
  if(context || !ctx || ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE || !folder || !fs::path(folder).is_absolute()) return 0;
  SodiumNR_SetBudgetWidth(0);
  base=folder;
  fs::create_directories(base);
  profile.clear();
  if(fs::exists(base/"SodiumNR.ini")) load(base/"SodiumNR.ini","[SodiumNR]");
  else if(source) load(source,"[RenoDX.DLSS5]");
  for(auto key:{"NRDiagnostics","NRDirectFinalWrite","NRPresentFgMotion",
                "NRPresentNonBlocking","NRPresentSdrBlackCorrection","NRSleepMode"})
    profile.try_emplace(key,"0");
  profile.try_emplace("NRRuntimePath","nvngx_dlssnr.dll");
  profile.try_emplace("NROfflinePasses","250");
  profile["ConfigVersion"]="7";
  profile["DX11Source"]="native";
  if(profile.contains("NRShotKey")) profile["NRScreenshotKey"]=profile["NRShotKey"];
  diagnostics=profile["NRDiagnostics"]=="1";
  sleep_mode=0;
  get(nullptr,nullptr,"NRSleepMode",sleep_mode);
  offline_passes=250;
  get(nullptr,nullptr,"NROfflinePasses",offline_passes);
  offline_passes=std::clamp(offline_passes,1u,4096u);
  prefer_fg=profile["NRPresentFgMotion"]=="1";
  nonblocking=profile["NRPresentNonBlocking"]=="1";
  nr::correct_present_black=profile["NRPresentSdrBlackCorrection"]=="1";
  nr::direct_final_write=profile["NRDirectFinalWrite"]=="1";
  runtime=fs::u8path(profile["NRRuntimePath"]);
  if(runtime.empty()) runtime=L"nvngx_dlssnr.dll";
  if(runtime.is_relative()) runtime=base/runtime;
  log(1,("NR runtime path: "+profile["NRRuntimePath"]).c_str());
  if(runtime.extension()!=L".dll") return 0;
  nr::addon_module=module;
  nr::shutting_down=false;
  load_model();
  unsigned stack=1;
  get(nullptr,nullptr,"NRPasses",stack);
  passes=std::clamp(stack,1u,4u);
  profile["NRPasses"]=std::to_string(passes.load());
  // Generic v10 stores one transfer mode. Older stage-based profiles may
  // have an explicit scene override. The UI edits the active game path.
  nr::LoadConfiguration();
  loadExtras();
  freshCapture=0;
  if(!profile.contains("NRSceneTransferMode"))nr::scene_transfer_mode=nr::transfer_mode.load();
  nr::stack_passes=passes.load();
  nr::d3d11_present_seen=true;
  nr::DecideDx11Route();
  sodium::Status init{};
  sodium::read(&init,sizeof(init));
  auto c=init.desired;
  unsigned point=c.before;
  if(get(nullptr,nullptr,"NRHookPoint",point) && point<=2)c.before=point;
  else if(st::Snapshot().Count(st::Point::Present))c.before=2;
  nr::hook_point=c.before;
  c.scale=std::clamp(c.scale,sodium::minScale,1.f);
  configure(profile,c);
  st::configuration=passes.load()*(c.before==2?64u:c.before?1u:8u);
  nr::nr_resolution_scale=c.scale;
  sodium::start(c);

  if(!save(profile)){ sodium::stop(); return 0; }
  ss::internal::shutdown_requested=false;
  ss::internal::worker_started=false;
  ctx->AddRef(); context=ctx; active=true;
  log(1,"standalone DX11 started");
  return 1;
} catch(...) {return 0;}
// Call from the host outside device locks, only while its Studio is foreground.
API unsigned SodiumNR_BackgroundDelay(unsigned studio,unsigned fg) {
  std::lock_guard guard(host::lifecycle);
  if(!host::active || !studio) { host::next_frame=0; return 0; }
  const auto now=GetTickCount64();
  unsigned interval=host::sleep_mode==1 && !fg ? 1000 : 500;
  unsigned wait=unsigned(std::min<ULONGLONG>(interval,host::next_frame>now?host::next_frame-now:0));
  host::next_frame=now+wait+interval;
  return wait;
}
namespace host {
struct Range { const nr::Setting& setting; float low=0, high=1; };
using namespace renodx::addons::dlss5::internal;
constexpr nr::Setting sceneTransfer{"NRTransferMode",&scene_transfer_mode,defaults::kSceneTransferMode,nr::SettingEffect::kNone};
constexpr nr::Setting sdrRestore{"NRSdrBlackRestore",&sdr_black_restore,defaults::kSdrBlackRestore,nr::SettingEffect::kNone};
constexpr nr::Setting passSetting{"NRPasses",&passes,1u,nr::SettingEffect::kHistory};
constexpr nr::Setting modelSettings[]={
 {"NRModelStyleSensitivity",&model[0],1.f,nr::SettingEffect::kNone},
 {"NRModelToneSensitivity",&model[1],1.f,nr::SettingEffect::kNone},
 {"NRModelStructureSensitivity",&model[2],1.f,nr::SettingEffect::kNone},
 {"NRModelSkinSensitivity",&model[3],1.f,nr::SettingEffect::kNone},
 {"NRModelMaskSensitivity",&model[4],1.f,nr::SettingEffect::kNone},
 {"NRModelEncoderShallowQGain",&model[5],1.f,nr::SettingEffect::kNone},
 {"NRModelEncoderDeepQGain",&model[6],1.f,nr::SettingEffect::kNone},
 {"NRModelGlobalAttentionQGain",&model[7],1.f,nr::SettingEffect::kNone},
 {"NRModelDecoderBroadQGain",&model[8],1.f,nr::SettingEffect::kNone},
 {"NRModelDecoderMediumQGain",&model[9],1.f,nr::SettingEffect::kNone},
 {"NRModelDecoderEntryQGain",&model[10],1.f,nr::SettingEffect::kNone},
 {"NRModelDecoderFineQGain",&model[11],1.f,nr::SettingEffect::kNone},
 {"NRModelSkip512Gain",&model[12],1.f,nr::SettingEffect::kNone},
 {"NRModelSkip256Gain",&model[13],1.f,nr::SettingEffect::kNone},
 {"NRModelSkip128Gain",&model[14],1.f,nr::SettingEffect::kNone},
 {"NRModelSkip64Gain",&model[15],1.f,nr::SettingEffect::kNone},
 {"NRModelFullLowGain",&model[16],1.f,nr::SettingEffect::kNone},
 {"NRModelFullSourceGain",&model[17],1.f,nr::SettingEffect::kNone},
 {"NRModelHistoryHeadGain",&model[18],1.f,nr::SettingEffect::kNone},
 {"NRModelVitFfnResidualGain",&model[19],1.f,nr::SettingEffect::kNone},
 {"NRModelVitAttentionResidualGain",&model[20],1.f,nr::SettingEffect::kNone},
 {"NRModelMidAttentionGain",&model[21],1.f,nr::SettingEffect::kNone},
 {"NRModelLateAttentionGain",&model[22],1.f,nr::SettingEffect::kNone},
 {"NRModelDecoderSkipGain",&model[23],1.f,nr::SettingEffect::kNone},
 {"NRModelRgbHeadGain",&model[24],1.f,nr::SettingEffect::kNone},
 {"NRModelStyleOffset",&model[25],0.f,nr::SettingEffect::kNone},
 {"NRModelToneOffset",&model[26],0.f,nr::SettingEffect::kNone},
 {"NRModelStructureOffset",&model[27],0.f,nr::SettingEffect::kNone},
 {"NRModelChromaDirection",&model[28],0.f,nr::SettingEffect::kNone},
 {"NRModelLumaDirection",&model[29],0.f,nr::SettingEffect::kNone},
 {"NRModelNoiseDirection",&model[30],0.f,nr::SettingEffect::kNone},
};
constexpr Setting grade0{"NRLayerExposure",&grade[0],0.f,SettingEffect::kHistory};
constexpr Setting stage0{"NRLayerExposureStage",&gradeStage[0],1u,SettingEffect::kHistory};
constexpr Setting grade1{"NRLayerTemperature",&grade[1],0.f,SettingEffect::kHistory};
constexpr Setting stage1{"NRLayerTemperatureStage",&gradeStage[1],1u,SettingEffect::kHistory};
constexpr Setting grade2{"NRLayerTint",&grade[2],0.f,SettingEffect::kHistory};
constexpr Setting stage2{"NRLayerTintStage",&gradeStage[2],1u,SettingEffect::kHistory};
constexpr Setting grade3{"NRLayerContrast",&grade[3],0.f,SettingEffect::kHistory};
constexpr Setting stage3{"NRLayerContrastStage",&gradeStage[3],1u,SettingEffect::kHistory};
constexpr Setting grade4{"NRLayerHighlights",&grade[4],0.f,SettingEffect::kHistory};
constexpr Setting stage4{"NRLayerHighlightsStage",&gradeStage[4],1u,SettingEffect::kHistory};
constexpr Setting grade5{"NRLayerShadows",&grade[5],0.f,SettingEffect::kHistory};
constexpr Setting stage5{"NRLayerShadowsStage",&gradeStage[5],1u,SettingEffect::kHistory};
constexpr Setting grade6{"NRLayerWhites",&grade[6],0.f,SettingEffect::kHistory};
constexpr Setting stage6{"NRLayerWhitesStage",&gradeStage[6],1u,SettingEffect::kHistory};
constexpr Setting grade7{"NRLayerBlacks",&grade[7],0.f,SettingEffect::kHistory};
constexpr Setting stage7{"NRLayerBlacksStage",&gradeStage[7],1u,SettingEffect::kHistory};
constexpr Setting grade8{"NRLayerVibrance",&grade[8],0.f,SettingEffect::kHistory};
constexpr Setting stage8{"NRLayerVibranceStage",&gradeStage[8],1u,SettingEffect::kHistory};
constexpr Setting grade9{"NRLayerSaturation",&grade[9],0.f,SettingEffect::kHistory};
constexpr Setting stage9{"NRLayerSaturationStage",&gradeStage[9],1u,SettingEffect::kHistory};
constexpr Setting modelLow{"NRModelSliderMin",&axisMin,-2.f,SettingEffect::kNone};
constexpr Setting modelHigh{"NRModelSliderMax",&axisMax,2.f,SettingEffect::kNone};
constexpr Setting slot{"NRModelArchetype",&archetype,1u,SettingEffect::kNone};
constexpr Setting whiteSource{"NRPresentWhiteSource",&present_white_source,defaults::kPresentWhiteSource,SettingEffect::kHistory};
constexpr Range controls[]={
 {kSetIntensity,0,2},{kSetPreset,0,3},{kSetStyle,0,2},
 {kSetLocalTone,0,2},{kSetLocalStructure,0,2},{kSetSkinIndependent},
 {kSetSkinStructure,-1,2},{kSetAutoMask},{kSetUiCorrection},{kSetDetailStability,0,2},
 {kSetLookMode},{kSetLookStrength,0,2},{kSetLookBrighten,0,2},{kSetLookDarken,0,2},
 {kSetLookColour,0,2},{kSetLookHue,0,2},{kSetLookTone,0,2},{kSetLookShadows,0,2},
 {kSetLookMidtones,0,2},{kSetLookHighlights,0,2},{kSetLookDetail,0,2},
 {kSetLookDetailRadius,.25f,4},{kSetLookHalo},{kSetLookHaloBrightSide},
 {kSetLookMaxBrighten,0,4},{kSetLookMaxDarken,0,4},{kSetLookMaxColour,0,2},
 {kSetLookStabilize,0,2},{kSetLookStabilizeMs,10,250},{kSetLookStabilizeDetail},
 {kSetLookUpsample,0,3},{sceneTransfer},{kSetTransferStrength},{kSetColorStrength},
 {kSetChromaClamp,.25f,2},{kSetStyleHighlightGuard,0,2},{kSetNeuralFloorGuard},
 {kSetCostMeter},{kSetGpuTimers},
 {passSetting,1,4},{kSetChainedHistory},
 {kSetPassIntensity[0],0,2},{kSetPassTransfer[0]},{kSetPassColor[0]},{kSetPassFollow[0]},
 {kSetPassStyle[0],0,2},{kSetPassLocalTone[0],0,2},{kSetPassStructure[0],0,2},
 {kSetPassSkin[0],-1,2},{kSetPassAutoMask[0]},{kSetPassUiCorrection[0]},
 {kSetPassIntensity[1],0,2},{kSetPassTransfer[1]},{kSetPassColor[1]},{kSetPassFollow[1]},
 {kSetPassStyle[1],0,2},{kSetPassLocalTone[1],0,2},{kSetPassStructure[1],0,2},
 {kSetPassSkin[1],-1,2},{kSetPassAutoMask[1]},{kSetPassUiCorrection[1]},
 {kSetPassIntensity[2],0,2},{kSetPassTransfer[2]},{kSetPassColor[2]},{kSetPassFollow[2]},
 {kSetPassStyle[2],0,2},{kSetPassLocalTone[2],0,2},{kSetPassStructure[2],0,2},
 {kSetPassSkin[2],-1,2},{kSetPassAutoMask[2]},{kSetPassUiCorrection[2]},
 {modelSettings[0],-1024,1024},
 {modelSettings[1],-1024,1024},
 {modelSettings[2],-1024,1024},
 {modelSettings[3],-1024,1024},
 {modelSettings[4],-1024,1024},
 {modelSettings[5],-1024,1024},
 {modelSettings[6],-1024,1024},
 {modelSettings[7],-1024,1024},
 {modelSettings[8],-1024,1024},
 {modelSettings[9],-1024,1024},
 {modelSettings[10],-1024,1024},
 {modelSettings[11],-1024,1024},
 {modelSettings[12],-1024,1024},
 {modelSettings[13],-1024,1024},
 {modelSettings[14],-1024,1024},
 {modelSettings[15],-1024,1024},
 {modelSettings[16],-1024,1024},
 {modelSettings[17],-1024,1024},
 {modelSettings[18],-1024,1024},
 {modelSettings[19],-1024,1024},
 {modelSettings[20],-1024,1024},
 {modelSettings[21],-1024,1024},
 {modelSettings[22],-1024,1024},
 {modelSettings[23],-1024,1024},
 {modelSettings[24],-1024,1024},
 {modelSettings[25],-1024,1024},
 {modelSettings[26],-1024,1024},
 {modelSettings[27],-1024,1024},
 {modelSettings[28],-1024,1024},
 {modelSettings[29],-1024,1024},
 {modelSettings[30],-1024,1024},
 // Append to preserve the v1 prefix for older hosts.
 {sdrRestore,0,3},{kSetDisplayPedestal,0,3},{kSetPqCalibration,.005f,16.f},
 {kSetDiffuseWhite,80,1000},{kSetPaperWhiteScale,.005f,16.f},
 {kSetCodecMode,0,5},{kSetSourceEncoding,0,5},
 {kSetMvecScaleX,-2,2},{kSetMvecScaleY,-2,2},{kSetDepthMode,0,2},
 {kSetFeedMode,0,2},{kSetNormGovernor,0,2},{kSetNormAttack,.1f,64},
 {kSetNormRelease,.05f,16},{kSetNormSlew,0,.5f},{kSetNormCutAware},
 {kSetLinearUnitNits,0,10000},{kSetProxyAnchor,.5f,32},
 {kSetPresentWhite,0,10000},{whiteSource,0,2},{kSetPresentUiCorrection},
 {grade0,-5,5},{stage0},
 {grade1,-1,1},{stage1},
 {grade2,-1,1},{stage2},
 {grade3,-1,1},{stage3},
 {grade4,-1,1},{stage4},
 {grade5,-1,1},{stage5},
 {grade6,-1,1},{stage6},
 {grade7,-1,1},{stage7},
 {grade8,-1,1},{stage8},
 {grade9,-1,1},{stage9},
 {modelLow,-1024,0},{modelHigh,.01f,1024},{slot,1,8},
};
void loadExtras(){
  for(auto& row:controls){
    auto& s=row.setting;
    if(!std::string_view(s.key).starts_with("NRLayer") && &s!=&modelLow && &s!=&modelHigh && &s!=&slot)continue;
    float v=s.fallback;
    if(!get(nullptr,nullptr,s.key,v) || v<row.low || v>row.high || (s.u && v!=std::trunc(v)))v=s.fallback;
    s.Store(v);
  }
}
struct Row { char key[48]; float value,stock,low,high; unsigned kind; };
static_assert(sizeof(Row)==68);
float staged[std::size(controls)]{};
bool pending=false;
void apply_controls(){
  if(!pending)return;
  pending=false;
  auto effect=nr::SettingEffect::kNone;
  for(size_t i=0;i<std::size(controls);++i){
    auto& s=controls[i].setting;
    if(s.Get()==staged[i])continue;
    s.Store(staged[i]);
    if(&s==&sceneTransfer && !profile.contains("NRSceneTransferMode"))
      nr::transfer_mode.store(nr::scene_transfer_mode.load());
    effect=std::max(effect,s.effect);
  }
  nr::stack_passes=passes.load();
  const auto plan=passes.load()*(st::Snapshot().Count(st::Point::Present)?64u:st::Snapshot().Count(st::Point::Render)?1u:8u);
  if(st::configuration.exchange(plan)!=plan)++nr::configuration_generation;
  nr::ApplySettingEffect(effect);
}
}
// Versioned fixed-width snapshot. Validate the entire batch before queuing it.
API int SodiumNR_SettingsV1(host::Row* rows,unsigned count,unsigned write) try {
  std::lock_guard guard(host::lifecycle);
  constexpr unsigned total=std::size(host::controls);
  if(!host::active)return 0;
  if(!rows)return write?0:total;
  if(count!=total && count!=109 && count!=107 && count!=102)return 0;
  const unsigned n=count;
  for(unsigned i=0;i<n;++i){
    auto& r=rows[i];
    auto& c=host::controls[i];
    auto& s=c.setting;
    unsigned kind=s.b?2:s.u?1:0;
    if(!write){
      r={};
      strcpy_s(r.key,s.key);
      r.value=host::pending?host::staged[i]:s.Get();
      r.stock=s.fallback;r.low=c.low;r.high=c.high;r.kind=kind;
    }else if(strncmp(r.key,s.key,sizeof(r.key)) || !std::isfinite(r.value) ||
      r.value<c.low || r.value>c.high || (kind && std::trunc(r.value)!=r.value))return 0;
  }
  if(write){
    auto updated=host::profile;
    for(unsigned i=0;i<n;++i){
      auto& s=host::controls[i].setting;
      float v=rows[i].value;
      const char* key=&s==&host::sceneTransfer && updated.contains("NRSceneTransferMode")
          ? "NRSceneTransferMode" : s.key;
      updated[key]=s.f?std::to_string(v):std::to_string(int(v));
    }
    sodium::Status status{};
    if(!sodium::read(&status,sizeof(status)) || !host::persist(updated,status.desired))return 0;
    if(!host::pending)for(unsigned i=n;i<total;++i)host::staged[i]=host::controls[i].setting.Get();
    for(unsigned i=0;i<n;++i)host::staged[i]=rows[i].value;
    host::pending=true;
  }
  return n;
} catch(...) {return 0;}
API int SodiumNR_ModelState(){
  std::lock_guard guard(host::lifecycle);
  for(unsigned i=0;i<axes::count;i++)
    if(host::model[i].load()!=host::initial[i])return 3;
  return host::model_state;
}
static int tick_frame(bool for_evaluation) try {
  std::lock_guard guard(host::lifecycle);
  if(!host::active) return 0;
  host::freshCapture=0;
  host::apply_controls();
  ++nr::presents_observed;
  nr::last_present_steady_ns=nr::SteadyNowNs();
  nr::evaluates_since_present=0;
  nr::RunLifecycleTick(nr::SteadyNowNs(),true);
  // Preserve hotkeys and GPU retirement while off. Pending changes MUST
  // enter Ngx11Evaluate, including the very first frame enabling NR.
  return !for_evaluation || nr::enabled.load() || sodium::pending.load();
} catch(...) {return 0;}
API int SodiumNR_Frame(){return tick_frame(false);}
API int SodiumNR_BeginEvaluation(){return tick_frame(true);}
API int SodiumNR_Created(const NVSDK_NGX_Handle* h,unsigned feature,const NVSDK_NGX_Parameter* p) try {
  std::lock_guard guard(host::lifecycle);
  if(!host::active || !h || !p) return 0;
  const renodx::addons::dlss5::bridge::ParameterView view(p,nullptr);
  renodx::addons::dlss5::RuntimeLock lock(nr::runtime_mutex);
  nr::RegisterCreatedFeatureLocked(h,NVSDK_NGX_Feature(feature),&view);
  return 1;
} catch(...) {return 0;}
API int SodiumNR_Releasing(NVSDK_NGX_Handle* h) try {
  std::lock_guard guard(host::lifecycle);
  if(!host::active || !h) return 0;
  nr::BridgeDeviceLock device(host::context);
  renodx::addons::dlss5::RuntimeLock lock(nr::runtime_mutex);
  host::freshCapture=0;
  nr::ForgetSourceHandleLocked(h);
  nr::RetireBridgeSetLocked(h);
  return 1;
} catch(...) {return 0;}
using Forward=NVSDK_NGX_Result (*)(void*);
API NVSDK_NGX_Result SodiumNR_Evaluate(ID3D11DeviceContext* ctx,const NVSDK_NGX_Handle* h,
 const NVSDK_NGX_Parameter* p,Forward fn,void* data) {
  if(!fn) return NVSDK_NGX_Result_FAIL_InvalidParameter;
  std::unique_lock guard(host::lifecycle,std::try_to_lock);
  if(!guard || !host::active || !h || !p || ctx!=host::context) return fn(data);
  bool called=false;
  NVSDK_NGX_Result result=NVSDK_NGX_Result_FAIL_InvalidParameter;
  auto once=[&] { if(!called){called=true; result=fn(data);} return result; };
  try {
    host::freshCapture=0;
    const auto serial=nr::present_capture_serial;
    auto r=nr::Ngx11Evaluate(0,"SodiumNR",ctx,h,p,once);
    if(NVSDK_NGX_SUCCEED(r) && nr::present_capture_serial!=serial)
      host::freshCapture=nr::present_capture_serial;
    return r;
  }
  catch(...) {return once();}
}
// Reporting only. Counts exclude driver caches and the vendor's model heap.
API int SodiumNR_MemoryV1(uint64_t* values,unsigned count) try {
  if(!values || count!=8) return 0;
  std::unique_lock guard(host::lifecycle,std::try_to_lock);
  if(!guard || !host::active) return 0;
  renodx::addons::dlss5::RuntimeTryLock lock(nr::runtime_mutex);
  if(!lock.owns_lock()) return 0;
  uint64_t live=0,retired=0;
  for(auto& [_,resources]:nr::worksets)live+=resources.allocated_bytes;
  for(auto& entry:nr::retired_final_resources)retired+=entry.resources.allocated_bytes;
  values[0]=nr::worksets.size();values[1]=live;
  values[2]=nr::retired_final_resources.size();values[3]=retired;
  values[4]=nr::active_features.load();values[5]=nr::retired_nr_features.size();
  values[6]=nr::bridge_sets.size();values[7]=nr::bridge_retired.size();
  return 1;
} catch(...) {return 0;}

// Called only at the game Present boundary. Never start a wait, destroy
// the host or change the user's persisted release policy to reclaim VRAM.
API int SodiumNR_TrimDisabled() try {
  std::unique_lock guard(host::lifecycle,std::try_to_lock);
  if(!guard || !host::active) return 0;
  sodium::Status s{};
  if(!sodium::read(&s,sizeof(s)) || s.desired.enabled) return 0;
  // Switching back to a different upscaler can stop all NGX evaluations.
  // Commit a pending Off at this frame boundary even in that case.
  if(sodium::pending.load()) {
    ++nr::presents_observed;
    auto frame=nr::EnterSodiumFrame();
  }
  if(nr::enabled.load() || sodium::pending.load()) return 0;
  if(nr::workset_free_policy.load()!=0) return 2;
  host::freshCapture=0;
  nr::ServiceDisabledNr(true);
  return nr::disabled_resources_released.load()?1:0;
} catch(...) {return 0;}
API int SodiumNR_Stop() try {
  std::lock_guard guard(host::lifecycle);
  if(!host::context) return 1;
  host::active=false;
  host::pending=false;
  sodium::stop();
  if(!nr::Shutdown()) return 0;
  // An uninitialized runtime can be retained deliberately by the loader.
  if(host::owner)host::restore_model(host::owner);
  ss::SignalShutdown();
  if(host::worker.joinable()) host::worker.join();
  host::context->Release(); host::context=nullptr;
  return 1;
} catch(...) {return 0;}


// Probe the real bridge before NGX creation. No model is loaded or evaluated.
API int SodiumNR_Probe() try {
  using namespace nr;
  std::lock_guard guard(host::lifecycle);
  if(!host::active || nr::intercepted_evaluations.load() || bridge_submitted_value.load() ||
     EnsureBridgeUp(host::context,true)!=kBridgeReady) return 0;
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width=desc.Height=64;
  ID3D11Texture2D* t11=nullptr;
  ID3D12Resource* t12=nullptr;
  auto hr=CreateSharedTwin(desc,DXGI_FORMAT_R16G16B16A16_FLOAT,
      D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,&t11,&t12);
  bool shared=SUCCEEDED(hr) && t12 && t12->GetDesc().Width==64;
  if(t11) t11->Release();
  if(t12) t12->Release();
  if(!shared || !bridge.depth_cs) return 0;
  if(FAILED(bridge.context11->Signal(bridge.fence_in11,1))) return 0;
  bridge.context11->Flush();
  auto deadline=GetTickCount64()+2000;
  while(bridge.fence_in12->GetCompletedValue()<1 && GetTickCount64()<deadline) Sleep(1);
  if(bridge.fence_in12->GetCompletedValue()!=1) return 0;
  bridge_submitted_value=1;
  if(FAILED(bridge.queue->Signal(bridge.fence_out12,1)) ||
     FAILED(bridge.queue->Signal(bridge.fence_done12,1))) return 0;
  return DrainBridgeQueue() && bridge.fence_out11->GetCompletedValue()==1;
} catch(...) {return 0;}

// Host passes synchronized guides, never stale captures. The host owns the
// backbuffer and must not also call Evaluate for a Present-only frame.
struct Guides {
  ID3D11Texture2D *motion,*depth;
  unsigned width,height,flags;
  float scale_x,scale_y;
};
struct Surface {
  unsigned size,encoding,reset,multiplier;
  ID3D11Texture2D* color;
  Guides game,fg;
};
namespace host {
// Standalone has no RenoDX game mod. A manual value wins. In Game mode
// fall back to paper white. Only Auto/Windows need the OS white level.
float present_white(bool offline) {
  using namespace nr;
  if(float manual=present_white_nits.load();manual>0)return manual;
  if(offline || present_white_source.load()==2u)return diffuse_white_nits.load();
  const auto now=SteadyNowNs();
  if(now-present_sdr_white_polled_ns.load()>=1000000000LL){
    present_sdr_white_polled_ns=now;
    HWND window=GetForegroundWindow();
    DWORD pid=0;
    MONITORINFOEXW display{};
    display.cbSize=sizeof(display);
    present_sdr_white=window && GetWindowThreadProcessId(window,&pid) && pid==GetCurrentProcessId()
        && GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&display)
        ? QueryDisplaySdrWhite(display.szDevice) : 0.f;
  }
  return present_sdr_white.load()>0 ? present_sdr_white.load() : diffuse_white_nits.load();
}
bool present(const Surface& f,bool offline) {
  using namespace nr;
  if(!active || !f.color || !enabled.load() || f.size!=sizeof(f) ||
     !f.multiplier || f.multiplier>8) return false;
  auto valid=[](const Guides& g) {
    if(!g.motion || !g.depth || !g.width || !g.height ||
       !std::isfinite(g.scale_x) || !std::isfinite(g.scale_y)) return false;
    for(auto t:{g.motion,g.depth}) {
      D3D11_TEXTURE2D_DESC d{}; t->GetDesc(&d);
      if(d.Width<g.width || d.Height<g.height || d.SampleDesc.Count!=1) return false;
    }
    return true;
  };
  bool use_fg=(prefer_fg && valid(f.fg)) || !valid(f.game);
  auto& g=use_fg?f.fg:f.game;
  if(!valid(g)) return false;
  for(auto t:{g.motion,g.depth,f.color}) {
    ID3D11Device *owner=nullptr,*current=nullptr;
    t->GetDevice(&owner); context->GetDevice(&current);
    bool same=owner==current;
    owner->Release(); current->Release();
    if(!same) return false;
  }
  D3D11_TEXTURE2D_DESC d{}; f.color->GetDesc(&d);
  PresentTarget target{};
  target.capture_display=true;
  target.ui_correction=present_ui_correction.load();
  if(f.encoding==3 && d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT) {
    target.hdr_mode=1;
    target.units={renodx::dlss5::codec::Encoding::Linear,true,80.f,false};
  } else if(f.encoding==2 && d.Format==DXGI_FORMAT_R10G10B10A2_UNORM) {
    target.hdr_mode=2;
    target.units={renodx::dlss5::codec::Encoding::Pq,true,10000.f,true};
  } else if(f.encoding!=1 || (d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM &&
             d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)) return false;
  if(target.hdr_mode && codec_mode!=1 && codec_mode!=3)
    target.divisor=renodx::dlss5::codec::PresentDivisor(target.units,
      present_white(offline),
      paper_white_scale.load(),pq_calibration.load());
  if(!offline && nonblocking && bridge_device_live && bridge.fence_done12 &&
     bridge.fence_done12->GetCompletedValue()<bridge_submitted_value.load()) return false;
  PrimeNgxLoaderSymbols(nullptr);
  static int jobs[2];
  std::optional<renodx::addons::dlss5::RuntimeLock> stream_lock; stream_lock.emplace(runtime_mutex);
  auto& stream=present_streams[&jobs[offline]];
  FeatureState contract{};
  contract.input_width=g.width; contract.input_height=g.height;
  contract.create_flags=g.flags;
  contract.has_motion_scale_x=contract.has_motion_scale_y=true;
  contract.motion_scale_x=g.scale_x; contract.motion_scale_y=g.scale_y;
  auto& block=FillPresentBlock(&stream,f.color,g.motion,g.depth,contract,d.Width,d.Height,
      use_fg?1.f:1.f/f.multiplier,f.reset);
  target.workset_key=reinterpret_cast<const ID3D12Resource*>(&stream);
  stream_lock.reset();
  st::Scope stage(st::Point::Present,st::Plan{64u*(offline?1u:passes.load())});
  const auto before=successful_evaluations.load();
  bool ok=RunBridge(context,stream.Handle(),&block,nullptr,&target) && successful_evaluations.load()!=before;
  if(!offline) sodium::result(ok,last_input_width,last_input_height,last_output_width,last_output_height);
  return ok;
}
}
// Consume only the guide copy produced by this game's successful Evaluate.
API int SodiumNR_PresentGame(IDXGISwapChain* swap,ID3D11Texture2D* texture) try {
  std::lock_guard guard(host::lifecycle);
  using namespace nr;
  const auto serial=std::exchange(host::freshCapture,0);
  if(!serial || !host::active || !enabled.load() || !st::Snapshot().Count(st::Point::Present))return 0;
  struct BackBuffer { ID3D11Texture2D* p=nullptr; ~BackBuffer(){if(p)p->Release();} } back;
  if(swap){
    if(FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&back.p))))return 0;
    texture=back.p;
  }
  if(!texture)return 0;
  D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);
  for(auto& g:present_guide_sets){
    if(!g.d3d11 || g.serial!=serial || g.output_width!=d.Width || g.output_height!=d.Height ||
       SteadyNowNs()-g.captured_ns>kPresentGuideMaxAgeNs)continue;
    auto& c=g.contract;
    if(c.motion_x || c.motion_y || c.depth_x || c.depth_y)return 0;
    Surface f{sizeof(Surface),d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT?3u:
      d.Format==DXGI_FORMAT_R10G10B10A2_UNORM?2u:1u,unsigned(c.frame_reset),1,texture,
      {g.motion11,g.depth11,c.input_width,c.input_height,c.create_flags,
       c.has_motion_scale_x?c.motion_scale_x:1.f,c.has_motion_scale_y?c.motion_scale_y:1.f}};
    return host::present(f,false);
  }
  return 0;
} catch(...){return 0;}
API int SodiumNR_Present(const Surface* f) try {
  std::unique_lock guard(host::lifecycle,std::defer_lock);
  if(host::nonblocking) { if(!guard.try_lock()) return 0; }
  else guard.lock();
  if(!f || !host::active) return 0;
  const auto frame=nr::EnterSodiumFrame();
  return !frame.bypass && host::present(*f,false);
} catch(...) {return 0;}

// A dedicated frozen capture, never a live swapchain. Restore the input on
// each pass, accumulating only model history. Leave source untouched.
API unsigned SodiumNR_Offline(const Surface* f,ID3D11Texture2D* source,
                            int (*cancel)(void*),void* data) try {
  std::unique_lock guard(host::lifecycle,std::try_to_lock);
  if(!guard || !host::active || !f || f->size!=sizeof(Surface) || !source ||
     !f->color || source==f->color) return 0;
  D3D11_TEXTURE2D_DESC a{},b{};
  source->GetDesc(&a); f->color->GetDesc(&b);
  if(a.Width!=b.Width || a.Height!=b.Height || a.Format!=b.Format ||
     a.ArraySize!=1 || b.ArraySize!=1 || a.MipLevels!=1 || b.MipLevels!=1 ||
     a.SampleDesc.Count!=1 || b.SampleDesc.Count!=1 || b.Usage!=D3D11_USAGE_DEFAULT) return 0;
  ID3D11Device *owner=nullptr,*current=nullptr;
  host::context->GetDevice(&current);
  for(auto t:{source,f->color}) {
    t->GetDevice(&owner);
    owner->Release();
    if(owner!=current) {current->Release();return 0;}
  }
  current->Release();
  auto input=*f;
  unsigned done=0;
  for(unsigned n=0;n<host::offline_passes+8 && done<host::offline_passes;n++) {
    if(cancel && cancel(data)) break;
    input.reset=done==0;
    host::context->CopyResource(input.color,source);
    bool ok=host::present(input,true);
    if(!nr::DrainBridgeQueue()) return 0;
    nr::RunLifecycleTick(nr::SteadyNowNs(),true);
    if(ok) ++done;
    else if(done || nr::direct_load_state==nr::DirectLoadState::Failed) return 0;
  }
  return done;
} catch(...) {return 0;}
