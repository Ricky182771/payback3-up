"""dlls.py LLVM_OBJDUMP CARPETA — falla si algún .exe, .dll o .pyd pide una DLL que no va en su carpeta (o en la del programa que lo carga) ni
trae Windows 10/11. Es lo que evita el "falta tal.dll" en otra PC."""
import re
import subprocess
import sys
from pathlib import Path

objdump, raiz = sys.argv[1], Path(sys.argv[2])
WINDOWS = set("""advapi32 authz bcrypt comctl32 comdlg32 crypt32 d3d11 d3d12 d3d9 dwmapi dwrite dxgi gdi32 imm32 iphlpapi kernel32 mpr msvcrt netapi32
ntdll ole32 oleaut32 psapi rpcrt4 setupapi shcore shell32 shlwapi user32 userenv uxtheme version winmm ws2_32 wtsapi32 wintrust secur32 cfgmgr32
propsys pathcch powrprof dbghelp mswsock ucrtbase normaliz""".split())
mal = 0
n = 0
for f in sorted(raiz.rglob("*")):
    if f.suffix.lower() not in (".exe", ".dll", ".pyd"):
        continue
    n += 1
    cerca = {p.name.lower() for d in {f.parent, raiz, *( [raiz / "python"] if (raiz / "python") in f.parents else [])} for p in d.iterdir()}
    for dll in re.findall(r"DLL Name: (\S+)", subprocess.run([objdump, "-p", str(f)], check=True, capture_output=True, text=True).stdout):
        d = dll.lower()
        if d in cerca or d.startswith(("api-ms-win-", "ext-ms-")) or d.removesuffix(".dll") in WINDOWS:
            continue
        mal += 1
        print(f"FALTA {dll}, la pide {f.relative_to(raiz)}")
print(f"dlls: {n} programas y bibliotecas, {mal} faltantes")
sys.exit(mal > 0)
