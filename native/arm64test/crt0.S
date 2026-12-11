// Início do executável de teste, no formato que os módulos do Switch usam: uma instrução de salto e o offset do MOD0 em +4.
    .section .text.crt0, "ax"
    .global _start
_start:
    b       real_start
    .word   __mod0 - _start
    .balign 4
__mod0:
    .ascii  "MOD0"
    .word   _DYNAMIC - __mod0
    .word   __bss_start__ - __mod0
    .word   __bss_end__ - __mod0
    .word   0, 0                  // eh_frame_hdr (não usado)
    .word   0                     // objeto do módulo (não usado)
real_start:
    stp     x29, x30, [sp, #-16]!
    mov     x29, sp
    bl      fc_main               // x0 = variante do teste
    svc     #0x7                  // ExitProcess: não volta
    b       .
