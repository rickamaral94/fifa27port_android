// Transições entre o código do jogo (guest) e o runtime (host). Os offsets são os de rt.h (GuestCtx em TLS+0x200).
//
// Do guest para o kernel HLE: o stub do .fx faz  stp x16,x30,[sp,#-16]! ; movz w16,#svc ; bl svc_entry
// e o svc_entry da ilha faz  str x17,[sp,#-16]! ; br fc27_svc_common.  Ao chegar aqui:
//   [sp] = x17 do guest, [sp+16] = x16 do guest, [sp+24] = x30 do guest, w16 = número do svc, x30 = volta para o stub.
// Salvamos o estado do guest no contexto da thread, trocamos para a pilha do host e para o x18 do host (o Android reserva x18;
// o Horizon não), chamamos fc27_svc_dispatch(KThread*, svc) e voltamos. O svc só pode mudar x0..x7 (o Horizon preserva o resto).
#define CTX_NZCV  0x100
#define CTX_FPCR  0x110
#define CTX_HSP   0x120
#define CTX_HX18  0x128
#define CTX_S19   0x130
#define CTX_Q     0x140

    .text
    .p2align 4
    .global fc27_svc_common
    .type fc27_svc_common, %function
fc27_svc_common:
    mrs     x17, tpidr_el0
    ldr     x17, [x17, #16]          // TLS_SLOT_APP: região TLS do guest
    add     x17, x17, #0x200         // contexto
    stp     x0, x1, [x17, #0x00]
    stp     x2, x3, [x17, #0x10]
    stp     x4, x5, [x17, #0x20]
    stp     x6, x7, [x17, #0x30]
    stp     x8, x9, [x17, #0x40]
    stp     x10, x11, [x17, #0x50]
    stp     x12, x13, [x17, #0x60]
    stp     x14, x15, [x17, #0x70]
    str     x18, [x17, #0x90]
    stp     x19, x30, [x17, #CTX_S19]
    mov     x19, x17
    ldr     x0, [sp]                 // x17 do guest
    ldr     x1, [sp, #16]            // x16 do guest
    stp     x1, x0, [x19, #0x80]
    ldr     x0, [sp, #24]            // x30 do guest
    str     x0, [x19, #0xF0]
    add     x0, sp, #32              // sp do guest antes do stub
    str     x0, [x19, #0xF8]
    mrs     x0, nzcv
    mrs     x1, fpsr
    stp     x0, x1, [x19, #CTX_NZCV]
    mrs     x0, fpcr
    str     x0, [x19, #CTX_FPCR]
    add     x0, x19, #CTX_Q
    stp     q0, q1, [x0, #0x00]
    stp     q2, q3, [x0, #0x20]
    stp     q4, q5, [x0, #0x40]
    stp     q6, q7, [x0, #0x60]
    stp     q16, q17, [x0, #0x100]
    stp     q18, q19, [x0, #0x120]
    stp     q20, q21, [x0, #0x140]
    stp     q22, q23, [x0, #0x160]
    stp     q24, q25, [x0, #0x180]
    stp     q26, q27, [x0, #0x1A0]
    stp     q28, q29, [x0, #0x1C0]
    stp     q30, q31, [x0, #0x1E0]
    ldr     x18, [x19, #CTX_HX18]
    mov     x1, sp
    ldr     x0, [x19, #CTX_HSP]
    mov     sp, x0
    str     x1, [sp, #-16]!          // sp atual do guest (com o quadro do stub), na pilha do host
    sub     x0, x19, #0x200          // KThread*
    mov     w1, w16
    bl      fc27_svc_dispatch
    ldr     x1, [sp], #16
    mov     sp, x1
    add     x0, x19, #CTX_Q
    ldp     q0, q1, [x0, #0x00]
    ldp     q2, q3, [x0, #0x20]
    ldp     q4, q5, [x0, #0x40]
    ldp     q6, q7, [x0, #0x60]
    ldp     q16, q17, [x0, #0x100]
    ldp     q18, q19, [x0, #0x120]
    ldp     q20, q21, [x0, #0x140]
    ldp     q22, q23, [x0, #0x160]
    ldp     q24, q25, [x0, #0x180]
    ldp     q26, q27, [x0, #0x1A0]
    ldp     q28, q29, [x0, #0x1C0]
    ldp     q30, q31, [x0, #0x1E0]
    ldp     x0, x1, [x19, #CTX_NZCV]
    msr     nzcv, x0
    msr     fpsr, x1
    ldr     x0, [x19, #CTX_FPCR]
    msr     fpcr, x0
    ldp     x0, x1, [x19, #0x00]
    ldp     x2, x3, [x19, #0x10]
    ldp     x4, x5, [x19, #0x20]
    ldp     x6, x7, [x19, #0x30]
    ldp     x8, x9, [x19, #0x40]
    ldp     x10, x11, [x19, #0x50]
    ldp     x12, x13, [x19, #0x60]
    ldp     x14, x15, [x19, #0x70]
    ldr     x18, [x19, #0x90]
    ldr     x17, [sp], #16           // x17 do guest; sp volta ao quadro {x16,x30} do stub
    ldp     x19, x30, [x19, #CTX_S19]
    ret
    .size fc27_svc_common, . - fc27_svc_common

// void fc27_enter_guest(KThread *t, uint64_t entry, uint64_t sp, uint64_t x0, uint64_t x1)
// Primeira entrada de uma thread no código do jogo. Não volta: a thread termina por ExitThread/ExitProcess (siglongjmp no C).
    .p2align 4
    .global fc27_enter_guest
    .type fc27_enter_guest, %function
fc27_enter_guest:
    stp     x29, x30, [sp, #-16]!
    add     x9, x0, #0x200
    mov     x10, sp
    sub     x10, x10, #64            // folga abaixo deste quadro
    str     x10, [x9, #CTX_HSP]
    str     x18, [x9, #CTX_HX18]
    mov     x16, x1
    mov     sp, x2
    mov     x0, x3
    mov     x1, x4
    adr     x30, fc27_guest_returned
    mov     x2, xzr
    mov     x3, xzr
    mov     x4, xzr
    mov     x5, xzr
    mov     x6, xzr
    mov     x7, xzr
    mov     x8, xzr
    mov     x9, xzr
    mov     x10, xzr
    mov     x17, xzr
    mov     x18, xzr
    mov     x29, xzr
    br      x16
    .size fc27_enter_guest, . - fc27_enter_guest

// Se a função de entrada de uma thread retornar: equivale a svc ExitThread (0x0A)
    .p2align 4
    .global fc27_guest_returned
fc27_guest_returned:
    stp     x16, x30, [sp, #-16]!
    str     x17, [sp, #-16]!
    movz    w16, #0x0A
    bl      fc27_svc_common
    brk     #0

// Um svc fora do alcance das ilhas (site trocado por BRK #0xF27): o handler de SIGTRAP montou o mesmo quadro do stub
// ([sp]=x17, [sp+16]=x16, [sp+24]=x30), pôs o número em w16 e trouxe o pc para cá. Na volta, BRK #0xF28 devolve x16/x30 e o pc.
    .p2align 4
    .global fc27_trap_svc
fc27_trap_svc:
    bl      fc27_svc_common
    brk     #0xF28
