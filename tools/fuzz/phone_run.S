// phone_run.S — ejecuta un caso del fuzz en el ARM real (banda "celular").
//
//   int pb_run(const State* in, State* out, void (*stub)(void));   // 0 = ok, 1 = excepción
//
// Carga TODO el estado de prueba (x0..x30, sp, NZCV, FPCR, v0..v31) desde *in, salta al stub
// del caso y guarda el estado resultante en *out. El problema es que no queda ningún registro
// libre ni pila válida (sp también es de prueba), así que:
//   * x30 de prueba viaja en TPIDR_EL0: el stub empieza con "mrs x30, tpidr_el0".
//   * Al terminar, pb_save_state guarda x0 en TPIDR_EL0 y usa x0 como base (direccionada con
//     adrp, sin necesitar otro registro) para volcar el resto.
//   * TPIDR_EL0 (TLS de bionic) y los registros callee-saved se restauran desde pb_save.
// Mientras se ejecuta el caso no se llama a libc. Si la instrucción provoca una excepción,
// el manejador de señales (phone_main.c) cambia el PC a pb_fault_landing.
//
// Desplazamientos de State (ver tests/test_fuzz.cpp): x[i] 8*i, sp 248, nzcv 256, fpcr 260, v 264.

  .text
  .p2align 2
  .globl pb_run
  .type pb_run, %function
pb_run:
  adrp x9, pb_save
  add  x9, x9, :lo12:pb_save
  stp  x19, x20, [x9, #0]
  stp  x21, x22, [x9, #16]
  stp  x23, x24, [x9, #32]
  stp  x25, x26, [x9, #48]
  stp  x27, x28, [x9, #64]
  stp  x29, x30, [x9, #80]
  mov  x10, sp
  str  x10, [x9, #96]
  stp  d8, d9, [x9, #104]
  stp  d10, d11, [x9, #120]
  stp  d12, d13, [x9, #136]
  stp  d14, d15, [x9, #152]
  mrs  x10, tpidr_el0
  str  x10, [x9, #168]
  str  x1, [x9, #176]
  mrs  x10, fpcr
  str  x10, [x9, #184]
  clrex                          // monitor exclusivo limpio en cada caso (como en Unicorn)
  ldr  w10, [x0, #260]
  msr  fpcr, x10
  ldr  w10, [x0, #256]
  msr  nzcv, x10
  ldr  x10, [x0, #240]           // x30 de prueba -> TPIDR_EL0
  msr  tpidr_el0, x10
  add  x10, x0, #264
  ldp  q0, q1, [x10], #32
  ldp  q2, q3, [x10], #32
  ldp  q4, q5, [x10], #32
  ldp  q6, q7, [x10], #32
  ldp  q8, q9, [x10], #32
  ldp  q10, q11, [x10], #32
  ldp  q12, q13, [x10], #32
  ldp  q14, q15, [x10], #32
  ldp  q16, q17, [x10], #32
  ldp  q18, q19, [x10], #32
  ldp  q20, q21, [x10], #32
  ldp  q22, q23, [x10], #32
  ldp  q24, q25, [x10], #32
  ldp  q26, q27, [x10], #32
  ldp  q28, q29, [x10], #32
  ldp  q30, q31, [x10], #32
  ldr  x10, [x0, #248]
  mov  sp, x10
  mov  x30, x2                   // destino del salto; el stub lo sobrescribe con el x30 de prueba
  ldp  x2, x3, [x0, #16]
  ldp  x4, x5, [x0, #32]
  ldp  x6, x7, [x0, #48]
  ldp  x8, x9, [x0, #64]
  ldp  x10, x11, [x0, #80]
  ldp  x12, x13, [x0, #96]
  ldp  x14, x15, [x0, #112]
  ldp  x16, x17, [x0, #128]
  ldp  x18, x19, [x0, #144]
  ldp  x20, x21, [x0, #160]
  ldp  x22, x23, [x0, #176]
  ldp  x24, x25, [x0, #192]
  ldp  x26, x27, [x0, #208]
  ldp  x28, x29, [x0, #224]
  ldp  x0, x1, [x0, #0]
  br   x30

  .globl pb_save_state
pb_save_state:
  msr  tpidr_el0, x0             // x0 de prueba, aparcado
  adrp x0, pb_save
  add  x0, x0, :lo12:pb_save
  ldr  x0, [x0, #176]            // State* out
  stp  x1, x2, [x0, #8]
  stp  x3, x4, [x0, #24]
  stp  x5, x6, [x0, #40]
  stp  x7, x8, [x0, #56]
  stp  x9, x10, [x0, #72]
  stp  x11, x12, [x0, #88]
  stp  x13, x14, [x0, #104]
  stp  x15, x16, [x0, #120]
  stp  x17, x18, [x0, #136]
  stp  x19, x20, [x0, #152]
  stp  x21, x22, [x0, #168]
  stp  x23, x24, [x0, #184]
  stp  x25, x26, [x0, #200]
  stp  x27, x28, [x0, #216]
  stp  x29, x30, [x0, #232]
  mrs  x1, tpidr_el0
  str  x1, [x0, #0]
  mov  x1, sp
  str  x1, [x0, #248]
  mrs  x1, nzcv
  str  w1, [x0, #256]
  mrs  x1, fpcr
  str  w1, [x0, #260]
  add  x1, x0, #264
  stp  q0, q1, [x1], #32
  stp  q2, q3, [x1], #32
  stp  q4, q5, [x1], #32
  stp  q6, q7, [x1], #32
  stp  q8, q9, [x1], #32
  stp  q10, q11, [x1], #32
  stp  q12, q13, [x1], #32
  stp  q14, q15, [x1], #32
  stp  q16, q17, [x1], #32
  stp  q18, q19, [x1], #32
  stp  q20, q21, [x1], #32
  stp  q22, q23, [x1], #32
  stp  q24, q25, [x1], #32
  stp  q26, q27, [x1], #32
  stp  q28, q29, [x1], #32
  stp  q30, q31, [x1], #32
  mov  w0, #0
  b    pb_restore

  .globl pb_fault_landing
pb_fault_landing:                // aquí salta el manejador de SIGSEGV/SIGBUS/SIGILL
  mov  w0, #1
pb_restore:
  adrp x9, pb_save
  add  x9, x9, :lo12:pb_save
  ldr  x10, [x9, #168]
  msr  tpidr_el0, x10
  ldr  x10, [x9, #184]
  msr  fpcr, x10
  ldr  x10, [x9, #96]
  mov  sp, x10
  ldp  x19, x20, [x9, #0]
  ldp  x21, x22, [x9, #16]
  ldp  x23, x24, [x9, #32]
  ldp  x25, x26, [x9, #48]
  ldp  x27, x28, [x9, #64]
  ldp  x29, x30, [x9, #80]
  ldp  d8, d9, [x9, #104]
  ldp  d10, d11, [x9, #120]
  ldp  d12, d13, [x9, #136]
  ldp  d14, d15, [x9, #152]
  ret

  .bss
  .p2align 4
pb_save:
  .space 192
