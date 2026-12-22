// astc_decode.wgsl — decodificador ASTC LDR 2D en compute, de un buffer a otro (M6, ruta GPU).
// Versión WGSL de src/compiler/glsl/astc_decoder.glsl de Mesa 26.3.2, con DECODE_8BIT (expande los extremos con
// (e << 8) | 0x80, lo mismo que la emulación de RADV) y sin HDR (color de error, como allí). Las particiones se
// calculan con la función del estándar en lugar de con una tabla. Las demás tablas, de texcompress_astc_luts.cpp.
//
// Copyright (c) 2020-2022 Hans-Kristian Arntzen
// Copyright (c) 2022 Intel Corporation
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

struct Params {
    src: u32,       // primer bloque ASTC, en palabras de 32 bits
    row: u32,       // bloques por fila en src
    size: vec2<i32>,
    block: vec2<i32>,
}
@group(0) @binding(0) var<storage, read> astc: array<u32>;
@group(0) @binding(1) var<storage, read_write> rgba: array<u32>;   // ancho redondeado a 4, filas seguidas
@group(0) @binding(2) var<storage, read> lut: array<u32>;
var<immediate> pc: Params;

// Posición de cada tabla en lut (gpu_luts() en bc7gpu.cpp). Los cuantizadores van en una palabra: bits, trits << 4,
// quints << 5, desplazamiento << 8.
const LUT_EP_QUANT = 0;
const LUT_EP_UNQUANT = 1152;
const LUT_WEIGHT_QUANT = 3200;
const LUT_WEIGHT_UNQUANT = 3216;
const LUT_TRIT_QUINT = 5264;

const ERROR_COLOR = vec4<i32>(255, 0, 255, 255);
var<private> bad: bool = false;

fn quantizer(i: i32) -> vec4<i32> {
    let q = i32(lut[i]);
    return vec4(q & 15, (q >> 4) & 1, (q >> 5) & 1, q >> 8);
}
fn bits(p: vec4<u32>, offset: i32, n: i32) -> i32 {
    if (n <= 0) { return 0; }
    let w = offset >> 5;
    let s = u32(offset & 31);
    var v = p[w] >> s;
    if (i32(s) + n > 32) { v |= p[w + 1] << (32u - s); }
    return i32(v & ((1u << u32(n)) - 1u));
}
fn bit_mask(n: i32) -> vec4<u32> {
    let k = vec4(n, n - 32, n - 64, n - 96);
    let m = (vec4(1u) << vec4<u32>(clamp(k, vec4(0), vec4(31)))) - 1u;
    return select(m, vec4(0xffffffffu), k >= vec4(32));
}
fn div3(v: i32) -> i32 { return (v * 0x5556) >> 16; }
fn div5(v: i32) -> i32 { return (v * 0x3334) >> 16; }

// El valor número `index` de una secuencia de enteros (ISE) que empieza en `start`.
fn ise(p: vec4<u32>, start: i32, index: i32, q: vec4<i32>) -> i32 {
    if (q.y != 0) {
        let blk = div5(index);
        let k = index - blk * 5;
        let s = start + blk * (5 * q.x + 8);
        var t = bits(p, s + q.x, 2) | (bits(p, s + q.x * 2 + 2, 2) << 2) | (bits(p, s + q.x * 3 + 4, 1) << 4) |
                (bits(p, s + q.x * 4 + 5, 2) << 5) | (bits(p, s + q.x * 5 + 7, 1) << 7);
        t = (i32(lut[LUT_TRIT_QUINT + t]) >> u32(3 * k)) & 7;
        return (t << u32(q.x)) | bits(p, s + k * q.x + div5(k * 8 + 4), q.x);
    }
    if (q.z != 0) {
        let blk = div3(index);
        let k = index - blk * 3;
        let s = start + blk * (3 * q.x + 7);
        var t = bits(p, s + q.x, 3) | (bits(p, s + q.x * 2 + 3, 2) << 3) | (bits(p, s + q.x * 3 + 5, 2) << 5);
        t = (i32(lut[LUT_TRIT_QUINT + 256 + t]) >> u32(3 * k)) & 7;
        return (t << u32(q.x)) | bits(p, s + k * q.x + div3(k * 7 + 2), q.x);
    }
    return bits(p, start + index * q.x, q.x);
}

struct Mode {
    grid: vec2<i32>,
    weight_mode: i32,
    parts: i32,
    seed: i32,
    cem: i32,
    config_bits: i32,
    primary_bits: i32,
    dual: bool,
}
fn block_mode(x: u32) -> Mode {
    var m: Mode;
    m.dual = (x & 0x400u) != 0u;
    let higher = extractBits(x, 2u, 2u);
    let a = i32(extractBits(x, 5u, 2u));
    let b = i32(extractBits(x, 7u, 2u));
    if ((x & 3u) != 0u) {
        m.weight_mode = i32(((x >> 4u) & 1u) | ((x << 1u) & 6u) | ((x >> 6u) & 8u));
        if (higher < 2u) { m.grid = vec2(b + 4 + 4 * i32(higher), a + 2); }
        else if (higher == 2u) { m.grid = vec2(a + 2, b + 8); }
        else if ((x & 0x100u) != 0u) { m.grid = vec2((b & 1) + 2, a + 2); }
        else { m.grid = vec2(a + 2, (b & 1) + 6); }
    } else {
        var p3 = i32(extractBits(x, 9u, 1u));
        if (b == 0) { m.grid = vec2(12, a + 2); }
        else if (b == 1) { m.grid = vec2(a + 2, 12); }
        else if (b == 2) {
            m.dual = false;
            p3 = 0;
            m.grid = vec2(a + 6, i32(extractBits(x, 9u, 2u)) + 6);
        }
        else if (a == 0) { m.grid = vec2(6, 10); }
        else if (a == 1) { m.grid = vec2(10, 6); }
        else { bad = true; }
        m.weight_mode = i32(extractBits(x, 4u, 1u) | (extractBits(x, 2u, 2u) << 1u)) | (p3 << 3u);
    }
    m.parts = i32(extractBits(x, 11u, 2u)) + 1;
    if (m.parts > 1) {
        m.seed = i32(extractBits(x, 13u, 10u));
        m.cem = i32(extractBits(x, 23u, 6u));
        m.primary_bits = 29;
        m.config_bits = select(25 + 3 * m.parts, 29, (m.cem & 3) == 0);
    } else {
        m.cem = i32(extractBits(x, 13u, 4u));
        m.primary_bits = 17;
        m.config_bits = 17;
    }
    if (m.dual) { m.config_bits += 2; }
    if (any(m.grid > pc.block) || (m.dual && m.parts > 3)) { bad = true; }
    return m;
}

fn weight(p: vec4<u32>, i: i32, q: vec4<i32>) -> i32 { return i32(lut[LUT_WEIGHT_UNQUANT + q.w + ise(p, 0, i, q)]); }
fn weight_bilinear(p: vec4<u32>, c: vec2<i32>, width: i32, stride: i32, offset: i32, f: vec2<i32>, q: vec4<i32>) -> i32 {
    let i = c.y * width + c.x;
    let p00 = weight(p, stride * i + offset, q);
    var p10 = p00;
    if (f.x != 0) { p10 = weight(p, stride * (i + 1) + offset, q); }
    var p01 = p00;
    var p11 = p10;
    if (f.y != 0) {
        p01 = weight(p, stride * (i + width) + offset, q);
        p11 = p01;
        if (f.x != 0) { p11 = weight(p, stride * (i + width + 1) + offset, q); }
    }
    let w11 = (f.x * f.y + 8) >> 4;
    let w10 = f.x - w11;
    let w01 = f.y - w11;
    let w00 = 16 - f.x - f.y + w11;
    return (p00 * w00 + p10 * w10 + p01 * w01 + p11 * w11 + 8) >> 4;
}

// select_partition del estándar (Khronos Data Format, "Partition Pattern Generation"), con z = 0.
fn partition_of(m: Mode, texel: vec2<i32>) -> i32 {
    var c = vec2<u32>(texel);
    if (pc.block.x * pc.block.y < 31) { c <<= vec2(1u); }
    let seed = u32(m.seed + (m.parts - 1) * 1024);
    var r = seed;
    r ^= r >> 15u; r -= r << 17u; r += r << 7u; r += r << 4u; r ^= r >> 5u;
    r += r << 16u; r ^= r >> 7u; r ^= r >> 3u; r ^= r << 6u; r ^= r >> 17u;
    var s1 = (vec4(r) >> vec4(0u, 8u, 16u, 24u)) & vec4(15u);    // seed1, 3, 5, 7
    var s2 = (vec4(r) >> vec4(4u, 12u, 20u, 28u)) & vec4(15u);   // seed2, 4, 6, 8
    s1 *= s1;
    s2 *= s2;
    let by_seed = select(5u, 4u, (seed & 2u) != 0u);
    let by_parts = select(5u, 6u, m.parts == 3);
    let odd = (seed & 1u) != 0u;
    s1 >>= vec4(select(by_parts, by_seed, odd));
    s2 >>= vec4(select(by_seed, by_parts, odd));
    var v = (s1 * c.x + s2 * c.y + (vec4(r) >> vec4(14u, 10u, 6u, 2u))) & vec4(63u);
    if (m.parts < 4) { v.w = 0u; }
    if (m.parts < 3) { v.z = 0u; }
    if (v.x >= v.y && v.x >= v.z && v.x >= v.w) { return 0; }
    if (v.y >= v.z && v.y >= v.w) { return 1; }
    return select(3, 2, v.z >= v.w);
}

struct Ep { a: vec4<i32>, b: vec4<i32> }
fn blue_contract(v: vec4<i32>) -> vec4<i32> { return vec4((v.r + v.b) >> 1u, (v.g + v.b) >> 1u, v.b, v.a); }
// (a, b) -> (a desplazado con signo, b con el bit alto de a)
fn bit_transfer(a: vec4<i32>, b: vec4<i32>) -> Ep {
    return Ep(extractBits((a >> vec4(1u)) & vec4(0x3f), 0u, 6u), (b >> vec4(1u)) | (a & vec4(0x80)));
}
fn endpoints(cem: i32, v: array<i32, 8>) -> Ep {
    let lo = vec4(v[0], v[2], v[4], v[6]);
    let hi = vec4(v[1], v[3], v[5], v[7]);
    switch (cem) {
        case 0: { return Ep(vec4(vec3(v[0]), 255), vec4(vec3(v[1]), 255)); }
        case 1: {
            let l0 = (v[0] >> 2u) | (v[1] & 0xc0);
            return Ep(vec4(vec3(l0), 255), vec4(vec3(min(l0 + (v[1] & 0x3f), 255)), 255));
        }
        case 4: { return Ep(vec4(vec3(v[0]), v[2]), vec4(vec3(v[1]), v[3])); }
        case 5: {
            let t = bit_transfer(hi, lo);
            let e0 = clamp(t.b, vec4(0), vec4(255));
            let e1 = clamp(t.a + t.b, vec4(0), vec4(255));
            return Ep(e0.xxxy, e1.xxxy);
        }
        case 6: { return Ep(vec4((vec3(v[0], v[1], v[2]) * v[3]) >> vec3(8u), 255), vec4(v[0], v[1], v[2], 255)); }
        case 10: { return Ep(vec4((vec3(v[0], v[1], v[2]) * v[3]) >> vec3(8u), v[4]), vec4(v[0], v[1], v[2], v[5])); }
        case 8, 12: {
            var e = Ep(lo, hi);
            if (cem == 8) { e.a.a = 255; e.b.a = 255; }
            if (hi.x + hi.y + hi.z < lo.x + lo.y + lo.z) { return Ep(blue_contract(e.b), blue_contract(e.a)); }
            return e;
        }
        case 9, 13: {
            let t = bit_transfer(hi, lo);
            var e = Ep(t.b, t.a + t.b);
            if (cem == 9) { e.a.a = 255; e.b.a = 255; }
            if (t.a.x + t.a.y + t.a.z < 0) { e = Ep(blue_contract(e.b), blue_contract(e.a)); }
            return Ep(clamp(e.a, vec4(0), vec4(255)), clamp(e.b, vec4(0), vec4(255)));
        }
        default: { bad = true; return Ep(vec4(0), vec4(0)); }   // HDR
    }
}

fn decode(p: vec4<u32>, texel: vec2<i32>) -> vec4<i32> {
    if ((p.x & 0x1ffu) == 0x1fcu) {   // color constante
        let s = vec4(bits(p, 12, 13), bits(p, 38, 13), bits(p, 25, 13), bits(p, 51, 13));   // min s, min t, max s, max t
        let whole = all(s == vec4(0x1fff));
        if (bits(p, 10, 2) != 3 || (p.x & 0x200u) != 0u || (!whole && any(s.xy >= s.zw))) { return ERROR_COLOR; }
        return vec4<i32>(vec4(p.z >> 8u, p.z >> 24u, p.w >> 8u, p.w >> 24u) & vec4(255u));
    }
    let m = block_mode(p.x);
    if (bad) { return ERROR_COLOR; }

    // Pesos
    let wq = quantizer(LUT_WEIGHT_QUANT + m.weight_mode);
    let planes = select(1, 2, m.dual);
    let nw = m.grid.x * m.grid.y * planes;
    let wbits = wq.x * nw + div5(nw * 8 * wq.y + 4) + div3(nw * 7 * wq.z + 2);
    if (wbits < 24 || wbits > 96 || nw > 64) { return ERROR_COLOR; }
    let rev = reverseBits(p).wzyx & bit_mask(wbits);
    let grid = (((1024 + pc.block / 2) / (pc.block - 1)) * texel * (m.grid - 1) + 32) >> vec2(6u);
    var w = vec4(weight_bilinear(rev, grid >> vec2(4u), m.grid.x, planes, 0, grid & vec2(15), wq));
    if (m.dual) {
        var extra = 0;
        if ((m.cem & 3) != 0) { extra = max(m.parts * 3 - 4, 0); }
        w[bits(p, 126 - wbits - extra, 2)] = weight_bilinear(rev, grid >> vec2(4u), m.grid.x, 2, 1, grid & vec2(15), wq);
    }

    // Modo de los extremos de la partición de este texel, y dónde empiezan
    var part = 0;
    var cem = m.cem;
    var first = 0;
    var pairs = (cem >> 2u) + 1;
    if (m.parts > 1) {
        part = partition_of(m, texel);
        if ((m.cem & 3) == 0) {
            pairs = ((m.cem >> 4u) + 1) * m.parts;
            cem >>= 2u;
            first = ((cem >> 2u) + 1) * part * 2;
        } else {
            let sel = u32(m.cem) >> 2u;
            let base = m.cem & 3;
            pairs = base * m.parts + i32(countOneBits(extractBits(sel, 0u, u32(m.parts))));
            first = (base * part + i32(countOneBits(extractBits(sel, 0u, u32(part))))) * 2;
            let extra = m.parts * 3 - 4;
            let all_bits = (bits(p, 128 - wbits - extra, extra) << 4u) | i32(sel);
            cem = 4 * (base - 1 + ((all_bits >> u32(part)) & 1)) + ((all_bits >> u32(m.parts + 2 * part)) & 3);
        }
    }
    if (pairs > 9) { return ERROR_COLOR; }
    let q = quantizer(LUT_EP_QUANT + 128 * (pairs - 1) + max(128 - m.config_bits - wbits, 0));
    if (all(q.xyz == vec3(0))) { return ERROR_COLOR; }
    let nv = pairs * 2;
    let data = p & bit_mask(m.primary_bits + q.x * nv + div5(q.y * 8 * nv + 4) + div3(q.z * 7 * nv + 2));
    var v: array<i32, 8>;
    for (var i = 0; i < 2 * ((cem >> 2u) + 1); i++) { v[i] = i32(lut[LUT_EP_UNQUANT + q.w + ise(data, m.primary_bits, first + i, q)]); }
    let e = endpoints(cem, v);
    if (bad) { return ERROR_COLOR; }
    return (((e.a << vec4(8u)) | vec4(0x80)) * (64 - w) + ((e.b << vec4(8u)) | vec4(0x80)) * w + 32) >> vec4(14u);
}

@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
    let stride = (pc.size.x + 3) & ~3;
    let at = vec2<i32>(id.xy);
    if (at.x >= stride || at.y >= ((pc.size.y + 3) & ~3)) { return; }
    let c = min(at, pc.size - 1);   // los bloques BC7 incompletos repiten el borde
    let b = c / pc.block;
    let o = pc.src + (u32(b.y) * pc.row + u32(b.x)) * 4u;
    let color = vec4<u32>(decode(vec4(astc[o], astc[o + 1u], astc[o + 2u], astc[o + 3u]), c - b * pc.block)) & vec4(255u);
    rgba[at.y * stride + at.x] = color.r | (color.g << 8u) | (color.b << 16u) | (color.a << 24u);
}
