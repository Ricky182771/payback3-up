#!/usr/bin/env bash
# litmus.sh — banco de concurrencia y de runtime (tareas 4 y 6 de M2).
#
# Compila tests/litmus/litmus.c a un .so AArch64 (sin libc), lo pasa por el MISMO pipeline que
# libpayback3.so (reconcile -> recomp) en cada modo de memoria, compila un
# test_litmus_<modo> por modo y los ejecuta. Además, el experimento "*_restrict": el mismo código
# con "rt::Ctx* __restrict c" (lo que permitiría a clang tener los registros invitados en
# registros del anfitrión), que es donde el modo plain deja de funcionar.
#
#   scripts/litmus.sh [plazo_s=5] [repeticiones=1]
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
L="$GENC/litmus"
B="$BUILDC/litmus"
mkdir -p "$L" "$B"

clang --target=aarch64-linux-android28 -ffreestanding -O2 -shared -nostdlib -fPIC -mno-outline-atomics -fasynchronous-unwind-tables \
  -fuse-ld=lld -Wl,-z,max-page-size=16384 -o "$B/liblitmus.so" tests/litmus/litmus.c
echo '{"functions": []}' > "$L/functions.json"   # sin Ghidra: los límites salen de las FDE (-fasynchronous-unwind-tables)
"$BUILD/relocdump" "$B/liblitmus.so" > "$L/relocs.tsv"
python3 -I tools/py/reconcile.py "$B/liblitmus.so" "$L/functions.json" "$L/relocs.tsv" "$L/entries.json" | tail -1
python3 -I tools/py/export_tsv.py "$L"

MODES="plain volatile relaxed hybrid"
for m in $MODES; do
  "$BUILD/recomp" --mem=$m "$B/liblitmus.so" "$L" emit litmus_$m ALL 2>/dev/null | tail -1
done
for m in plain relaxed hybrid; do
  d="$L/recomp/litmus_${m}_restrict"
  rm -rf "$d" && cp -r "$L/recomp/litmus_$m" "$d"
  sed -i -E 's/^((\[\[gnu::noinline\]\] )?(static )?void [gb]_[0-9a-f]+\(rt::Ctx\* )c\)/\1__restrict c)/' "$d"/funcs_*.cpp
done
ALL="$MODES plain_restrict relaxed_restrict hybrid_restrict"
cmake -S . -B "$BUILD" >/dev/null
ninja -C "$BUILD" -j3 $(for m in $ALL; do echo test_litmus_$m; done) | tail -1
for m in $ALL; do
  echo "== $m"
  # Un fallo de litmus (plain_restrict se cuelga a propósito) no para el script; que el banco ni
  # siquiera llegue a su resumen (no carga, se cae) sí.
  out=$("$BUILD/test_litmus_$m" "$B/liblitmus.so" "${1:-5}" "${2:-1}" 2>&1) || true
  echo "$out"
  grep -q "^resumen litmus" <<< "$out" || { echo "litmus.sh: test_litmus_$m no llegó a ejecutarse" >&2; exit 1; }
done
