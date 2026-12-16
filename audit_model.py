"""Read-only offline audit. Does not load or modify the DLL. Requires pefile."""
import argparse
import configparser
import hashlib
import struct
from pathlib import Path
import pefile

def weights(path):
    pe=pefile.PE(str(path),fast_load=True)
    pe.parse_data_directories(directories=[2])
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if t.id!=10:
            continue
        for n in t.directory.entries:
            if str(n.name)=="WEIGHTS_HT":
                resource=n.directory.entries[0].data.struct
                return pe.get_data(resource.OffsetToData,resource.Size)
    raise ValueError("no RT_RCDATA/WEIGHTS_HT")

def directory(data):
    def size(offset):
        return struct.unpack_from("<Q",data,offset)[0]
    if size(0)!=len(data):
        raise ValueError("unrecognized container size")
    pos=8
    entries={}
    while pos<len(data):
        n=size(pos)
        pos+=8
        if not 0<n<=256:
            raise ValueError("invalid name length")
        key=data[pos:pos+n].decode("ascii")
        pos+=n
        length=size(pos)
        pos+=8
        if key in entries or length<8 or length!=size(pos) or pos+length>len(data):
            raise ValueError("invalid entry "+key)
        entries[key]=length
        pos+=length
    return entries

if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("ini",type=Path)
    ap.add_argument("runtime",type=Path)
    ap.add_argument("--generic",type=Path)
    args=ap.parse_args()
    config=configparser.ConfigParser(interpolation=None,strict=False)
    config.optionxform=str
    config.read(args.ini,encoding="utf-8-sig")
    keys=sorted(k for k in config["RenoDX.DLSS5"] if k.startswith("NRModel"))
    binary=args.runtime.read_bytes()
    generic=args.generic.read_bytes() if args.generic else None
    data=weights(args.runtime)
    entries=directory(data)
    print("runtime SHA256",hashlib.sha256(binary).hexdigest())
    print("WEIGHTS_HT bytes",len(data),"records",len(entries),"model keys",len(keys))
    for key in keys:
        def contains(blob):
            return key.encode() in blob or key.encode("utf-16le") in blob
        print(key,"runtime",contains(binary),"generic",contains(generic) if generic else "-")
    print("Named layer records are not a verified tensor layout. No weights were changed.")
