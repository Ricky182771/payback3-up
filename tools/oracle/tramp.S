// tramp.S — trampolines del oráculo nativo (M3, tarea 2). aarch64-linux-android.
//
// Cada import del .so original (y cada entrada de las tablas JNI / vtables falsas) apunta a una
// ranura: "mov x16, #i; b tramp_common". tramp_common guarda los registros de argumentos en un
// struct Regs en la pila y llama a tramp_dispatch(Regs*, i) (oracle.cpp), que:
//   * reenvía a la función real de bionic con fwd_call (copiando 256 bytes de argumentos de pila,
//     así sirve para variádicas sin conocer sus tipos) y registra la llamada en la traza; o
//   * construye un Ctx y llama al MISMO shim void(Ctx*) que usa el PC (Android/JNI/Vulkan falsos).
// Al volver, x0/x1/q0/q1 salen de Regs.
//
// Regs (224 bytes): x0..x8 @0, q0..q7 @80, sp del llamador @208, x29 de este marco @216.
// x16/x17 (IP0/IP1) son libres al entrar en una función: x16 lleva el número de ranura.
// x18 (pila de sombra de Android) no se toca.

        .text
        .global tramp_slots, tramp_slots_end, tramp_common, fwd_call
        .p2align 4
tramp_slots:
        .set i, 0
        .rept 4096
        movz x16, #i
        b tramp_common
        .set i, i + 1
        .endr
tramp_slots_end:

        .p2align 4
tramp_common:
        stp x29, x30, [sp, #-16]!
        mov x29, sp
        sub sp, sp, #224
        stp x0, x1, [sp, #0]
        stp x2, x3, [sp, #16]
        stp x4, x5, [sp, #32]
        stp x6, x7, [sp, #48]
        str x8, [sp, #64]
        stp q0, q1, [sp, #80]
        stp q2, q3, [sp, #112]
        stp q4, q5, [sp, #144]
        stp q6, q7, [sp, #176]
        add x9, x29, #16
        str x9, [sp, #208]
        str x29, [sp, #216]
        mov x0, sp
        mov w1, w16
        bl tramp_dispatch
        ldp x0, x1, [sp, #0]
        ldp q0, q1, [sp, #80]
        add sp, sp, #224
        ldp x29, x30, [sp], #16
        ret

// void fwd_call(void* fn, Regs* r, uint64_t stack_src, uint64_t nbytes)  (nbytes múltiplo de 16)
// Carga x0..x8 y q0..q7 de r, pone nbytes de stack_src en la cima de la pila, llama a fn y
// guarda x0/x1/q0/q1 en r.
        .p2align 4
fwd_call:
        stp x29, x30, [sp, #-32]!
        mov x29, sp
        str x19, [sp, #16]
        mov x19, x1
        mov x9, x0
        sub sp, sp, x3
        cbz x3, 2f
        mov x10, #0
1:      ldr x11, [x2, x10]
        str x11, [sp, x10]
        add x10, x10, #8
        cmp x10, x3
        b.lo 1b
2:      ldp q0, q1, [x19, #80]
        ldp q2, q3, [x19, #112]
        ldp q4, q5, [x19, #144]
        ldp q6, q7, [x19, #176]
        ldr x8, [x19, #64]
        ldp x6, x7, [x19, #48]
        ldp x4, x5, [x19, #32]
        ldp x2, x3, [x19, #16]
        ldp x0, x1, [x19, #0]
        blr x9
        stp x0, x1, [x19, #0]
        stp q0, q1, [x19, #80]
        mov sp, x29
        ldr x19, [sp, #16]
        ldp x29, x30, [sp], #32
        ret
