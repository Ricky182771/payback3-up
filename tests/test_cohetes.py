"""Prueba gráfica con el .so del usuario y GDB.

PB3_GDB=tests/test_cohetes.py scripts/m4_run.sh analysis/cohetes 180 \
    PB3_INPUT_PLAY=scripts/guiones/cohetes.txt PB3_HUD=0 PB3_PRESENT=mailbox &&
    grep -qx 'exit=0' analysis/cohetes/exit.txt

Ejecutar con un HOME temporal y el libpb3.so de la versión en LD_LIBRARY_PATH.
"""

import math
import os
import struct
import tomllib
from pathlib import Path

import gdb


root = Path(__file__).resolve().parents[1]
target = os.getenv("TARGET", "3.0.6")
with (root / "targets" / f"{target}.toml").open("rb") as file:
    doc = tomllib.load(file)
offsets = {
    name: spec[key]
    for section, key in (("functions", "addr"), ("datos", "addr"), ("puntos", "addr"), ("campos", "valor"))
    for name, spec in doc[section].items()
}


def read(address, fmt):
    fmt = "<" + fmt
    return struct.unpack(fmt, gdb.selected_inferior().read_memory(address, struct.calcsize(fmt)))


def registers():
    return read(int(gdb.parse_and_eval("$rdi")), "31Q")


def player():
    base = read(int(gdb.parse_and_eval("&'_ZN2rt6g_baseE'")), "Q")[0]
    if not base:
        return base, 0, 0
    index = read(base + offsets["kPlayer"], "i")[0]
    if not 0 <= index < 16:
        return base, 0, 0
    player_addr = base + offsets["kPlayers"] + index * offsets["pStride"]
    obj = read(player_addr + offsets["pObject"], "h")[0]
    return base, player_addr, read(base + offsets["kObjects"] + 8 * obj, "Q")[0] if 0 <= obj < 2048 else 0


def on_foot(obj):
    typ = read(obj + offsets["oType"], "Q")[0]
    return (
        typ
        and read(typ + offsets["tKind"], "B")[0] == offsets["kPerson"]
        and not read(obj + offsets["oVehicle"], "Q")[0]
    )


class RocketAmmo(gdb.Breakpoint):
    def stop(self):
        _, _, obj = player()
        if obj and read(obj + offsets["oWeapon"], "i")[0] == 105 and on_foot(obj):
            gdb.selected_inferior().write_memory(obj + offsets["oRocketAmmo"], struct.pack("<h", 12))
            self.enabled = False
            gdb.write("cohetes: munición preparada\n")
        return False


shots = []


class Launch(gdb.Breakpoint):
    def stop(self):
        x = registers()
        base, player_addr, obj = player()
        if x[30] != base + offsets["rLaunchSample"] or not obj or x[2] != obj or not on_foot(obj):
            return False
        pitch = read(player_addr + offsets["pCameraPitch"], "i")[0]
        camera = (offsets["kLevelPitch"] - pitch) / 16
        vx, vy, vz = read(x[0] + offsets["oRocketVelocity"], "3f")
        rocket = math.degrees(math.atan2(vy, math.hypot(vx, vz))) if math.hypot(vx, vy, vz) else math.nan
        shots.append((camera, rocket))
        gdb.write(f"cohete {len(shots)}: cámara {camera:.3f}°, velocidad inicial {rocket:.3f}°\n")
        return False


def library_loaded(event):
    if Path(event.new_objfile.filename).name == "libpb3.so":
        gdb.write("cohetes: biblioteca cargada\n")
        probes.extend((
            RocketAmmo(f"*g_{offsets['fnAmmo']:x}", internal=True),
            Launch(f"*g_{offsets['fnLaunchSample']:x}", internal=True),
        ))
        gdb.events.new_objfile.disconnect(library_loaded)


gdb.execute("set print thread-events off")
gdb.execute("set debuginfod enabled off")
gdb.execute("set disable-randomization off")
probes = []
gdb.events.new_objfile.connect(library_loaded)
gdb.execute("run")

expected = (0.0, 20.0, -15.0)
if gdb.convenience_variable("_exitcode") != 0 or len(shots) != len(expected) or any(
    abs(camera - nominal) > 2 or not math.isfinite(rocket) or abs(rocket - camera) > 5
    for (camera, rocket), nominal in zip(shots, expected)
):
    gdb.write(f"cohetes: esperados tres disparos a {expected}°, medidos {shots}\n", gdb.STDERR)
    gdb.execute("quit 1")
gdb.write("cohetes: tres ángulos correctos\n")
