using System;
using System.Runtime.InteropServices;
using FramePerfect;
for (int i=0;i<32;i++) {
    var m=NativeLibrary.Load(System.IO.Path.GetFullPath("out/fixture/renodx-dlss5.addon64"));
    try {
        if (SodiumNR.TryAccess(m+1,null,out _) ||
            !SodiumNR.TryAccess(m,null,out var initial) || initial.Requested!=0 ||
            !SodiumNR.TryAccess(m,new SodiumNR.Config{Enabled=1,Before=1,Scale=.66f},out var s) ||
            s.Requested!=1 || s.Desired.Scale!=.66f || s.Applied.Before!=0)
            throw new Exception("ABI or request failure");
    } finally { NativeLibrary.Free(m); }
    if (SodiumNR.TryAccess(m,null,out _)) throw new Exception("stale binding");
}
Console.WriteLine("32 fixture reloads passed");
if (System.IO.File.Exists("out/SodiumNR.dll")) {
    var actual=new SodiumNRHost(System.IO.Path.GetFullPath("out/SodiumNR.dll"));
    if (actual.Start(0,System.IO.Path.GetFullPath("out/smoke")) || !actual.TryStop())
        throw new Exception("invalid DX11 context accepted");
    Console.WriteLine("standalone managed binding passed");
}
