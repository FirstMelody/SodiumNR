#pragma once
// Only touch private data pages of our own newly loaded model. Restore the
// original bytes after NGX shutdown and before releasing the module reference.
std::vector<axes::Edit> changes;
unsigned char* weights=nullptr;
HMODULE owner=nullptr;
bool write_data(unsigned char* data,const std::vector<axes::Edit>& edits,bool undo){
  struct Page {void* address;DWORD old;};
  std::vector<Page> pages;
  SYSTEM_INFO info{};GetSystemInfo(&info);
  for(auto& e:edits){
    auto address=(uintptr_t)(data+e.offset);
    auto mask=uintptr_t(info.dwPageSize)-1;
    for(auto p=address&~mask;p<address+e.size;p+=info.dwPageSize){
      if(!pages.empty() && pages.back().address==(void*)p)continue;
      MEMORY_BASIC_INFORMATION mbi{};
      if(!VirtualQuery((void*)p,&mbi,sizeof mbi)||mbi.Type!=MEM_IMAGE ||
          (mbi.Protect!=PAGE_READONLY && mbi.Protect!=PAGE_WRITECOPY))return false;
      pages.push_back({(void*)p,0});
    }
  }
  size_t opened=0;
  for(auto& page:pages){
    if(!VirtualProtect(page.address,info.dwPageSize,PAGE_WRITECOPY,&page.old))break;
    opened++;
  }
  bool ok=opened==pages.size();
  if(ok)for(auto& e:edits)memcpy(data+e.offset,undo?&e.original:&e.value,e.size);
  for(size_t i=0;i<opened;i++){
    DWORD unused;
    VirtualProtect(pages[i].address,info.dwPageSize,pages[i].old,&unused);
  }
  return ok;
}
void apply_model(HMODULE m,const std::string& sha,bool exclusive) try {
  if(initial==axes::stock())return;
  if(!exclusive || owner || sha!="CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED")
    throw std::runtime_error("unsupported or shared runtime");
  auto res=FindResourceW(m,L"WEIGHTS_HT",RT_RCDATA);
  auto data=res?(unsigned char*)LockResource(LoadResource(m,res)):nullptr;
  if(!data)throw std::runtime_error("resource missing");
  auto edits=axes::plan({data,SizeofResource(m,res)},initial,has_directions?&directions:nullptr);
  if(!write_data(data,edits,false))throw std::runtime_error("resource not private");
  weights=data;owner=m;changes=std::move(edits);model_state=2;
  log(1,("NR model values changed: "+std::to_string(changes.size())).c_str());
} catch(const std::exception& e){
  model_state=-1;log(1,e.what());
}
void restore_model(HMODULE m){
  if(owner!=m)return;
  if(!write_data(weights,changes,true))log(1,"resource restore failed");
  changes.clear();owner=nullptr;weights=nullptr;
}
