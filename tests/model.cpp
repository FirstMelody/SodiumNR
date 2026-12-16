#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <map>
#include <string>
#include <fstream>
#include <cassert>
#include <cstdio>
#include "../model_axes.h"

namespace host {
axes::Values initial=axes::stock();
axes::Directions directions{};
bool has_directions=false;
int model_state=0;
void log(int,const char* msg){puts(msg);}
#include "../model_resource.h"
}
int wmain(int argc,wchar_t** argv){
  using namespace host;
  assert(argc==3);
  std::ifstream f(argv[2],std::ios::binary);
  has_directions=bool(f.read((char*)&directions,sizeof directions));
  assert(has_directions);
  // Load resources as an image without running any vendor code.
  HMODULE m=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  assert(m);
  auto res=FindResourceW(m,L"WEIGHTS_HT",RT_RCDATA);
  auto ptr=(unsigned char*)LockResource(LoadResource(m,res));
  axes::Bytes data(ptr,SizeofResource(m,res));
  std::vector<unsigned char> original(data.begin(),data.end());
  assert(axes::plan(data,initial,nullptr).empty());
  for(unsigned i=0;i<axes::count;i++){
    auto test=axes::stock();
    test[i]+=.25f;
    auto v=axes::plan(data,test,&directions);
    printf("%s: %zu\n",axes::names[i],v.size());
    assert(!v.empty());
    initial[i]=test[i];
  }
  apply_model(m,"unknown",true);
  assert(model_state==-1 && !owner);
  apply_model(m,"CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED",true);
  assert(model_state==2 && owner==m);
  for(auto e:changes)assert(!memcmp(ptr+e.offset,&e.value,e.size));
  restore_model(m);
  assert(!owner && !memcmp(original.data(),ptr,data.size()));
  FreeLibrary(m);
  puts("PASS 31 model axes and byte-exact restore");
}
