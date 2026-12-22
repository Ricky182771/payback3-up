#!/usr/bin/env python3
"""memwatch.py PID LOG — vigila la memoria mientras corre el juego (M4).

Cada 0,25 s escribe en LOG (con fsync: sobrevive a un cierre de la terminal) la RAM del proceso, la
del sistema, el swap y la memoria de la GPU (VRAM + GTT, de sysfs: es de todo el sistema). Si queda
poca, cierra SOLO ese PID: SIGTERM (SDL lo convierte en cierre de ventana) y SIGKILL a los 3 s.
Límites: PB3_GPU_MAX_MB (3200: con ~3900 amdgpu rechazó órdenes y cayó la terminal) y
PB3_RAM_MIN_MB (600 de MemAvailable)."""
import glob, os, signal, sys, time
pid, log = int(sys.argv[1]), sys.argv[2]
gpu_max = int(os.environ.get("PB3_GPU_MAX_MB", 3200))
ram_min = int(os.environ.get("PB3_RAM_MIN_MB", 600))
dev = next(iter(glob.glob("/sys/class/drm/card*/device/mem_info_gtt_used")), None)
dev = dev and os.path.dirname(dev)
def kv(path):
    with open(path) as f:
        return {l.split(":")[0]: int(l.split()[1]) // 1024 for l in f if l.rstrip().endswith("kB")}
def gpu(k):
    with open(f"{dev}/mem_info_{k}_used") as f:
        return int(f.read()) >> 20
t0, term_at = time.monotonic(), None
with open(log, "w") as out:
    def put(s):
        out.write(s + "\n"); out.flush(); os.fsync(out.fileno())
    put(f"# {time.strftime('%F %T')} pid {pid}, límites: GPU {gpu_max} MB, MemAvailable {ram_min} MB")
    put("t_s\tRSS\tswap_proc\tMemAvailable\tswap_libre\tVRAM\tGTT\tGPU_total")
    while True:
        try:
            p = kv(f"/proc/{pid}/status")
        except OSError:
            break
        if "VmRSS" not in p:   # zombi: ya terminó
            break
        m = kv("/proc/meminfo")
        v, g = (gpu("vram"), gpu("gtt")) if dev else (0, 0)
        t = time.monotonic() - t0
        put(f"{t:.2f}\t{p['VmRSS']}\t{p.get('VmSwap', 0)}\t{m['MemAvailable']}\t{m['SwapFree']}\t{v}\t{g}\t{v + g}")
        if term_at is None and (v + g > gpu_max or m["MemAvailable"] < ram_min):
            put(f"# LÍMITE a los {t:.2f} s: SIGTERM"); os.kill(pid, signal.SIGTERM); term_at = t
        elif term_at is not None and t - term_at > 3:
            put("# sigue vivo: SIGKILL"); os.kill(pid, signal.SIGKILL); break
        time.sleep(0.25)
    put("# fin")
