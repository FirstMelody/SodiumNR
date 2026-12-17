#pragma once
#include <cstdint>
#include <cmath>
#include <atomic>
#include <cstring>
#include <mutex>
namespace sodium {
using U = uint32_t;
struct Config {
  U enabled, before, follow;
  float scale;
  bool operator==(const Config&) const = default;
};
struct Status {
  U size, version, capabilities, running;
  Config desired, applied;
  uint64_t requested, committed, delivered, skipped, sample;
  U workW, workH, targetW, targetH, modelUs, totalUs;
};
struct Api {
  U size, version;
  int (*read)(Status*, U);
  int (*submit)(const Config*, U);
};
struct Info { const char* key; float low, high; U kind, reserved; };
struct Value { const char* key; float value; U reserved; };
struct Legacy {
  U size, version;
  int (*describe)(U,Info*);
  int (*get)(const char*,float*);
  int (*set)(const Value*,U);
};
static_assert(sizeof(Status)==112 && sizeof(Api)==24 && sizeof(Legacy)==32);
#ifdef SODIUM_STANDALONE
inline constexpr U maxOrder=2;
inline constexpr float minScale=.33f;
#else
inline constexpr U maxOrder=1;
inline constexpr float minScale=.5f;
#endif
inline constexpr Info fields[] = {
  {"NeuralUplift",0,1,2}, {"NRHookPoint",0,float(maxOrder),1},
  {"NRFollowInputRes",0,1,2}, {"NRResolutionScale",minScale,1,0}
};
inline std::mutex gate;
enum Capability : U { Toggle=1, Order=2, Resolution=4, Dimensions=8, GpuTiming=16, ExtendedOrder=32 };
inline constexpr U capabilities = Toggle|Order|Resolution|Dimensions|GpuTiming|(maxOrder==2?U(ExtendedOrder):0u);
inline Status state{sizeof(Status),1,capabilities};
inline std::atomic_bool pending{};
inline std::atomic_uint64_t epoch{};
inline uint64_t boundary = UINT64_MAX;
inline U readers{};
inline bool deferred{};
inline void start(Config c) {
  std::lock_guard lock(gate);
  state = {sizeof(Status),1,capabilities,1,c,c};
  pending=false;
  epoch=0;
  deferred=false;
  boundary = UINT64_MAX;
}
inline void stop() {
  std::lock_guard lock(gate);
  state.running = 0;
}
inline int read(Status* out,U size) {
  std::lock_guard lock(gate);
  if (!out || size < sizeof(Status)) return 0;
  *out=state;
  return 1;
}
inline bool valid(Config c) {
  return c.enabled<=1 && c.before<=maxOrder && c.follow<=1 &&
         c.scale>=minScale && c.scale<=1.f;
}
inline int queue(Config c) { // gate held
  if (!state.running || !valid(c)) return 0;
  if (c!=state.desired) { state.desired=c; ++state.requested; pending=true; }
  return 1;
}
inline int submit(const Config* c,U size) {
  std::lock_guard lock(gate);
  return c && size==sizeof(Config) && queue(*c);
}
inline int describe(U i,Info* out) {
  if (!out || i>=4) return 0;
  *out=fields[i]; return 1;
}
inline int get(const char* key,float* out) {
  std::lock_guard lock(gate);
  if (!key || !out || !state.running) return 0;
  auto c=state.desired;
  const float values[]={float(c.enabled),float(c.before),float(c.follow),c.scale};
  for (U i=0;i<4;i++) if (!strcmp(fields[i].key,key)) { *out=values[i]; return 1; }
  return 0;
}
inline int set(const Value* values,U count) {
  if (!values || !count || count>4) return 0;
  std::lock_guard lock(gate);
  auto c=state.desired;
  for (U n=0;n<count;n++) {
    auto [key,x,reserved]=values[n];
    if (!key || !std::isfinite(x)) return 0;
    U i=0;
    while (i<4 && strcmp(key,fields[i].key)) ++i;
    if (i==4 || x<fields[i].low || x>fields[i].high ||
        (fields[i].kind && std::trunc(x)!=x)) return 0;
    switch(i) {
      case 0: c.enabled=U(x); break;
      case 1: c.before=U(x); break;
      case 2: c.follow=U(x); break;
      case 3: c.scale=x; break;
    }
  }
  return queue(c);
}
// Only publish between evaluations. Never hold gate across a driver call.
struct Frame {
  bool bypass=false;
  template<class Apply> Frame(uint64_t present, Apply apply) {
    std::lock_guard lock(gate);
    if (!readers && boundary!=present && state.running) {
      boundary=present;
      deferred=false;
      if (state.committed!=state.requested) {
        if (!apply(state.desired)) { deferred=bypass=true; ++state.skipped; ++readers; return; }
        state.applied=state.desired;
        state.committed=state.requested;
        pending=false;
        epoch=state.committed;
        state.workW=state.workH=state.targetW=state.targetH=0;
        state.modelUs=state.totalUs=0;
      }
    }
    bypass=deferred;
    ++readers;
  }
  Frame(const Frame&)=delete;
  ~Frame() { std::lock_guard lock(gate); --readers; }
};
inline void result(bool ok,U w,U h,U tw,U th) {
  std::lock_guard lock(gate);
  if (!ok) { ++state.skipped; return; }
  ++state.delivered;
  state.workW=w; state.workH=h; state.targetW=tw; state.targetH=th;
}
inline void timing(uint64_t epoch,U model,U total) {
  std::lock_guard lock(gate);
  if (epoch!=state.committed || !state.running || !state.applied.enabled || !total) return;
  ++state.sample; state.modelUs=model; state.totalUs=total;
}
inline const Api api{sizeof(Api),1,read,submit};
inline const Legacy legacy{sizeof(Legacy),1,describe,get,set};
}
