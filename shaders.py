from pathlib import Path
import subprocess
import gamut
out=Path("out/embed")
out.mkdir(exist_ok=True,parents=True)
gamut.write_table(out/"gamut.hlsli")
with (out/"shaders.h").open("w") as h:
    print("#include <span>",file=h)
    for src in sorted(Path("shaders").glob("*.hlsl")):
        name,profile,_=src.name.split(".")
        target=out/(name+".h")
        subprocess.run(["fxc","/nologo","/O3","/I",str(out),"/T",profile,"/Vn","data_"+name,"/Fh",target,src],check=True)
        print(f'#include "{name}.h"\ninline constexpr std::span<const unsigned char> __{name}(data_{name});',file=h)
    # Vulkan device registration is disabled in this DX11 build.
    for src in Path("shaders").glob("*.slang"):
        print(f'inline constexpr std::span<const unsigned char> __{src.name.split(".")[0]}{{}};',file=h)
