# Build a private translation unit from the pinned Generic sources.
# ReShade declarations remain available for unused UI code only.
from pathlib import Path
import shutil
root=Path("out/core")
root.mkdir(parents=True,exist_ok=True)
shutil.copytree("ui",root/"ui",dirs_exist_ok=True)
for p in Path(".").glob("*.hpp"):
 s=p.read_text(encoding="utf8")
 def sub(a,b):
  global s
  assert a in s,a
  s=s.replace(a,b)
 s=s.replace("reshade::log::message(","host::log(").replace("reshade::get_config_value(","host::get(").replace("reshade::set_config_value(","host::set(")
 s=s.replace("renodx::utils::path::GetReShadeBasePath()", "host::base")
 if p.name=="dlssnr.hpp":
  begin=s.index("inline std::filesystem::path FindNrRuntimePath() {")
  end=s.index("\n}",begin)
  s=s[:begin]+"inline std::filesystem::path FindNrRuntimePath() { return host::runtime;"+s[end:]
  sub("    ToggleNrFromHotkey(toggle_key, false);", """    sodium::Status status{};
    if (sodium::read(&status,sizeof(status))) {
      status.desired.enabled ^= 1;
      sodium::submit(&status.desired,sizeof(status.desired));
    }""")
  sub("    HMODULE module = LoadLibraryWSeh(symbols.nr_path.c_str(), &load_exception);",
      "    bool exclusive_model = !GetModuleHandleW(symbols.nr_path.c_str());\n    HMODULE module = LoadLibraryWSeh(symbols.nr_path.c_str(), &load_exception);")
  sub("        symbols.nr_module = module;", "        host::apply_model(module,symbols.nr_sha256,exclusive_model);\n        symbols.nr_module = module;")
  sub("    FreeLibrary(unload);","    host::restore_model(unload);\n    FreeLibrary(unload);")
  sub("  ReadIniRawValues();","  // Host parses only the selected profile.")

  sub('  reinterpret_cast<QueueExecuteCommandListsFn>(\n      real_queue_execute_command_lists)(queue, count, command_lists);','  queue->ExecuteCommandLists(count, command_lists);')
 if p.name=="d3d11_bridge.hpp":
  sub("stages::configuration.store(c.before ? 1u : 8u);","stages::configuration.store(host::passes.load() * (c.before==2 ? 64u : c.before ? 1u : 8u));")
  sub("hook_point = c.before ? kHookRender : kHookUpscaled;", "hook_point = c.before==2 ? kHookPresent : c.before ? kHookRender : kHookUpscaled;")
  sub("  InstallQueueCompletionHooks(bridge.queue);","  queue_tracking_active = true;")
  sub("bridge.queue->ExecuteCommandLists(1, lists);","HookedQueueExecuteCommandLists(bridge.queue, 1, lists);")
 if p.name=="screenshot.hpp":
  sub("std::thread(WorkerLoop).detach();","host::worker = std::thread(WorkerLoop);")
 (root/p.name).write_text(s,encoding="utf8")
