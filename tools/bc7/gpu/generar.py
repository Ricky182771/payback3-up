#!/usr/bin/env python3
"""generar.py — los SPIR-V de la ruta GPU (M6): astc_decode.wgsl y el codificador BC7 de block_compression 0.3.0.

Uso: generar.py BLOCK_COMPRESSION_DIR NAGA SALIDA_DIR
Escribe SALIDA_DIR/{astc_decode,bc7_encode}.spv (lo que incluye bc7gpu.cpp, en tools/bc7/gpu). Solo hace falta al cambiar un shader.

block_compression (MIT, (c) 2025 Nils Hasenbanck, (c) 2016-2024 Intel) lee una textura y los ajustes de un buffer; aquí
lee y escribe buffers y solo lleva los modos 1, 4, 5 y 6 (el porqué, más abajo).
"""
import re, subprocess, sys, tempfile, pathlib
crate, naga, out = pathlib.Path(sys.argv[1]), sys.argv[2], pathlib.Path(sys.argv[3])
here = pathlib.Path(__file__).parent

src = (crate / 'src/shader/bc7.wgsl').read_text()
def sub(old, new, count=1):
    global src
    n = src.count(old)
    if n != count: sys.exit(f'bc7.wgsl: {n} veces en lugar de {count}: {old[:60]!r}')
    src = src.replace(old, new)
sub(src[src.index('struct Uniforms {'):src.index('struct Settings {')], 'struct Uniforms { width: u32, height: u32 }\n\n')
sub(src[src.index('@group(0) @binding(0)'):src.index('fn sq(')], '''@group(0) @binding(0) var<storage, read> rgba: array<u32>;
@group(0) @binding(1) var<storage, read_write> block_buffer: array<u32>;
var<immediate> uniforms: Uniforms;
var<private> settings: Settings;

''')
sub('            let pixel_y = yy * 4u + y + uniforms.texture_y_offset;\n', '            let pixel_y = yy * 4u + y;\n')
sub('textureLoad(source_texture, vec2<u32>(pixel_x, pixel_y), 0)', 'unpack4x8unorm(rgba[pixel_y * ((uniforms.width + 3u) & ~3u) + pixel_x])')
sub('uniforms.blocks_offset + (yy * block_width * 4u + xx * 4u)', 'yy * block_width * 4u + xx * 4u')
rs = (crate / 'src/settings.rs').read_text()
def profile(name):
    body = re.search(r'impl BC7Settings.*?pub const fn %s\(\) -> Self \{\s*Self \{(.*?)\n        \}' % name, rs, re.S).group(1)
    v = {k: x.replace('true as _', '1').replace('false as _', '0') for k, x in re.findall(r'(\w+): (\[.*?\]|[^,\n]+),', body)}
    arr = lambda t, n: f'array<u32, {n}>({t.strip("[]")})'
    return (f'Settings({arr(v["refine_iterations"], 8)}, {arr(v["mode_selection"], 4)}, {v["skip_mode2"]}, {v["fast_skip_threshold_mode1"]}, '
            f'{v["fast_skip_threshold_mode3"]}, {v["fast_skip_threshold_mode7"]}, {v["mode45_channel0"]}, {v["refine_iterations_channel"]}, {v["channels"]})')
# RADV expande cada función en cada llamada: con las del original (una por modo y 8 modos), compilar cuesta 16 s, con la
# carga del juego parada. Quedan los modos 6, 4 y 5, que cubren el alfa, y el 1 (dos particiones, opaco), que es el que
# necesitan los mapas de normales. El modo del 1 es constante a propósito: decidido en ejecución, los arrays van a memoria
# y es cinco veces más lento (los trabajos de 12 Mtexels pasaban de 2 s y el kernel reiniciaba la GPU).
def cut(first, after): return src[src.index(first):src.index(after)]
sub(cut('fn bc7_enc_mode45(', 'fn bc7_enc_mode6('), """fn bc7_enc_mode45(state: ptr<function, State>, block: ptr<function, array<f32, 64>>) {
    var best: Mode45Parameters;
    var best_err = (*state).best_err;
    for (var k = 0u; k < 3u; k++) {   // modo 4 sin y con los índices cambiados, y modo 5
        let mode = select(4u, 5u, k == 2u);
        for (var p = settings.mode45_channel0; p < settings.channels; p++) {
            bc7_enc_mode45_candidate(&best, &best_err, block, mode, p, k & 1u);
        }
        if (k != 0u && best_err < (*state).best_err) {
            (*state).best_err = best_err;
            bc7_code_mode45(state, &best, mode);
        }
    }
}

""")
sub(cut('fn bc7_enc_mode7(', 'fn compress_block_bc7_core('), """fn bc7_enc_mode1(state: ptr<function, State>, block: ptr<function, array<f32, 64>>) {
    if ((*state).opaque_err != 0.0) { return; }
    var full_stats: array<f32, 15>;
    compute_stats_masked(&full_stats, block, 0xFFFFFFFFu, 3u);
    var part_list: array<i32, 64>;
    for (var part = 0; part < 64; part++) {
        part_list[part] = part + i32(block_pca_bound_split(block, get_pattern_mask(part, 0u), full_stats, 3u)) * 64;
    }
    partial_sort_list(&part_list, 64, 8);
    bc7_enc_mode01237(state, block, 1u, part_list, 4u);
}

""")
sub(cut('fn compress_block_bc7_core(', 'fn compute_opaque_err('), """fn compress_block_bc7_core(state: ptr<function, State>, block: ptr<function, array<f32, 64>>) {
    bc7_enc_mode6(state, block);
    bc7_enc_mode45(state, block);
    bc7_enc_mode1(state, block);
}

""")
sub('var<private> settings: Settings;\n', f'const settings = {profile("alpha_fast")};\n')
sub('fn compress_bc7(', 'fn main(')

out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    enc = pathlib.Path(tmp) / 'bc7_encode.wgsl'
    enc.write_text(src)
    for path in (here / 'astc_decode.wgsl', enc):
        subprocess.run([naga, str(path), str(out / f'{path.stem}.spv'), '--compact', '--entry-point', 'main'], check=True)
