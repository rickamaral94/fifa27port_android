// Início do programa de teste do guest, no formato de um módulo do Switch: salto + offset do MOD0 em +4. Como não há rtld, o próprio
// programa aplica as suas relocações relativas (como o crt0 de um homebrew faz) e depois chama fc_main(handle da thread principal).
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
    .word   0, 0
    .word   0
real_start:
    mov     x19, x1                  // handle da thread principal (x1 do loader)
    adr     x0, _start
    adrp    x1, _DYNAMIC
    add     x1, x1, #:lo12:_DYNAMIC
    bl      fc_relocate
    mov     x0, x19
    bl      fc_main
    svc     #0x7                     // ExitProcess
    b       .

// Ponto de entrada das threads criadas pelo teste: x0 = argumento
    .text
    .global fc_thread_entry
fc_thread_entry:
    bl      fc_thread_main
    svc     #0xA                     // ExitThread
    b       .
