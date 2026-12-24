.syntax unified
.cpu cortex-m33
.thumb

.section .text.vos_cc_printf_asm
.global cc_printf
.global vos_cc_x_printf
.global vos_cc_x_sprintf

.extern vos_cc_printf
.extern sprintf
.extern vos_cc_printf_sprintf

/* Optimization-safe trampolines: r0 = etype, sp = exact caller arg block */
.type vos_cc_x_printf,%function
.thumb_func
vos_cc_x_printf:
    mov  r2, sp
    movs r1, #1
    b    vos_cc_printf_sprintf

.type vos_cc_x_sprintf,%function
.thumb_func
vos_cc_x_sprintf:
    mov  r2, sp
    movs r1, #0
    b    vos_cc_printf_sprintf

/* int cc_printf(void *stk, int wrds, int prnt); */
.type cc_printf,%function
.thumb_func
cc_printf:
    push {r4-r7,lr}
    mov  r4, r0
    mov  r5, r1
    mov  r6, sp
    mov  r7, r2

    /* Ensure final SP after pushing wrds words is 8-byte aligned */
    lsls r0, r5, #2
    mov  r1, sp
    eors r0, r1
    lsls r0, #29
    lsrs r0, #31
    beq  .Laligned
    sub  sp, #4

.Laligned:
    lsls r0, r5, #2
    mov  r1, sp
    subs r1, r0
    mov  sp, r1

    mov  r0, sp
    mov  r1, r4
    mov  r2, r5
.Lcopy:
    cmp  r2, #0
    beq  .Lregs
    ldm  r1!, {r3}
    stm  r0!, {r3}
    subs r2, #1
    b    .Lcopy

.Lregs:
    cmp  r5, #0
    beq  .Lcall
    pop  {r0}
    cmp  r5, #1
    beq  .Lcall
    pop  {r1}
    cmp  r5, #2
    beq  .Lcall
    pop  {r2}
    cmp  r5, #3
    beq  .Lcall
    pop  {r3}

.Lcall:
    cmp  r7, #0
    bne  .Ldo_printf
    bl   sprintf
    b    .Ldone
.Ldo_printf:
    bl   vos_cc_printf

.Ldone:
    mov  sp, r6
    pop  {r4-r7,pc}
