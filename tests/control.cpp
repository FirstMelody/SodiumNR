#include "../sodium.hpp"
#include <cassert>
#include <thread>
#include "../stage_plan.hpp"
using namespace sodium;
#ifdef FIXTURE
extern "C" __declspec(dllexport) const Api* SodiumNR_GetApi(U version) {
  static const auto init=[] { start({1,0,0,1}); return true; }();
  return version==1 ? &api : nullptr;
}
#else
int main() {
  Config after{1,0,0,1}, before{1,1,1,1}, bad{1,2,0,1};
  Status s{};
  assert(!submit(&after,16));
  start(after);
  assert(!read(&s,111) && !submit(&bad,16) && !submit(&after,15));
  Value changes[]={{"NRHookPoint",1},{"NRResolutionScale",NAN}};
  assert(!legacy.set(changes,2));
  float value;
  assert(legacy.get("NRHookPoint",&value) && value==0);
  assert(!set(nullptr,1));
  changes[1].value=.75f;
  assert(legacy.set(changes,2));
  int applies=0;
  auto apply=[&](Config c){
    ++applies;
    using namespace renodx::addons::dlss5::stages;
    configuration=c.before ? 1 : 8;
    assert(Snapshot().Total()==1 && Snapshot().Count(Point::Render)==c.before);
    return true;
  };
  { Frame blocked(0,[](Config){return false;}); assert(blocked.bypass); }
  { Frame a(1,apply);
    assert(state.applied.scale==.75f);
    std::thread writer([&]{ for(int i=0;i<10000;++i) assert(submit(&before,16)); });
    writer.join();
    Frame overlapping(2,apply);
    assert(applies==1);
  }
  { Frame same(1,apply); assert(applies==1); }
  { Frame next(2,apply); assert(applies==2 && state.applied==before); }
  result(true,1280,720,1920,1080);
  timing(1,18,20);
  assert(state.sample==0);
  timing(2,18,20);
  assert(read(&s,sizeof(s)) && s.modelUs==18 && s.workW==1280 && s.delivered==1);
  after.enabled=0;
  assert(submit(&after,16));
  { Frame off(3,apply); assert(!state.applied.enabled && !state.totalUs); }
  stop();
  assert(!submit(&before,16));
  start(before);
  assert(state.requested==0 && state.sample==0);
}
#endif
