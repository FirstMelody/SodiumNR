"""Exercise the standalone control ABI across game exits without SodiumNR_Stop."""
import ctypes as ct
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run_child(dll, directory, expected, wanted):
    device, context = ct.c_void_p(), ct.c_void_p()
    create = ct.WinDLL("d3d11").D3D11CreateDevice
    assert create(None, 1, None, 0, None, 0, 7, ct.byref(device), None, ct.byref(context)) == 0
    lib = ct.CDLL(dll)
    lib.SodiumNR_Start.argtypes = ct.c_void_p, ct.c_wchar_p, ct.c_wchar_p
    assert lib.SodiumNR_Start(context, directory, None)
    u = ct.c_uint32
    call = ct.CFUNCTYPE(ct.c_int, ct.c_void_p, u)

    class Api(ct.Structure):
        _fields_ = [('size', u), ('version', u), ('read', call), ('submit', call)]

    lib.SodiumNR_GetApi.restype = ct.POINTER(Api)
    api = lib.SodiumNR_GetApi(1).contents
    status = (u * 28)()
    assert api.read(status, ct.sizeof(status)) and status[4] == int(expected), list(status[:8])
    config = (u * 4)(*status[4:8])
    config[0] = int(wanted)
    ini = Path(directory) / 'SodiumNR.ini'
    if expected != wanted and os.getenv('NR_TEST_WRITE_FAILURE'):
        temp = ini.with_suffix('.tmp')
        temp.mkdir()
        assert not api.submit(config, ct.sizeof(config))
        assert api.read(status, ct.sizeof(status)) and status[4] == int(expected)
        assert 'NeuralUplift=' + expected in ini.read_text()
        temp.rmdir()
    assert api.submit(config, ct.sizeof(config))
    # No Frame, Evaluate, Stop, or Python cleanup before termination.
    os._exit(0)


if __name__ == '__main__':
    if len(sys.argv) == 5:
        run_child(*sys.argv[1:])
    dll = Path(sys.argv[1] if len(sys.argv) > 1 else 'out/SodiumNR.dll').resolve()
    with tempfile.TemporaryDirectory() as directory:
        ini = Path(directory) / 'SodiumNR.ini'
        ini.write_text('[SodiumNR]\nNeuralUplift=1\nNRResolutionScale=0.750000\nKeepMe=42\n')
        expected = '1'
        for wanted in '00110':
            subprocess.run([sys.executable, __file__, str(dll), directory, expected, wanted], check=True)
            values = ini.read_text().splitlines()
            assert 'NeuralUplift=' + wanted in values, [v for v in values if v.startswith('NeuralUplift=')]
            assert 'KeepMe=42' in values and 'NRResolutionScale=0.750000' in values
            expected = wanted
    print('PASS: 5 process starts, switches survive exit without Stop, other keys preserved')
