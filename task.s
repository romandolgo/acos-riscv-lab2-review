    .text
    .option norvc
    .option norelax
    .globl _start
    .type _start, @function

_start:
    lui t2, 0xabcde
    auipc t2, 1
    addi t2, gp, -1
    slli t2, gp, 31
    slti t2, gp, -1
    sltiu t2, gp, -1
    xori t2, gp, -1
    srli t2, gp, 31
    srai t2, gp, 31
    ori t2, gp, -1
    andi t2, gp, -1

    add t2, gp, tp
    sub t2, gp, tp
    sll t2, gp, tp
    slt t2, gp, tp
    sltu t2, gp, tp
    xor t2, gp, tp
    srl t2, gp, tp
    sra t2, gp, tp
    or t2, gp, tp
    and t2, gp, tp

    mul t2, gp, tp
    mulh t2, gp, tp
    mulhsu t2, gp, tp
    mulhu t2, gp, tp
    div t2, gp, tp
    divu t2, gp, tp
    rem t2, gp, tp
    remu t2, gp, tp
    fence iorw, iorw
    fence.tso

    lb a0, 1(s8)
    lh a1, 2(s8)
    lw a2, 0(s8)
    lbu a3, 1(s8)
    lhu a4, 2(s8)
    sb tp, 4(s8)
    sh t0, 6(s8)
    sw gp, 8(s8)

    lw a5, 0(s9)
    lw a5, 0(s10)
    lw a5, 0(s11)
    lw a5, 0(s10)
    lw a5, 0(s8)
    lw a5, 0(s9)
    lw a5, 0(t3)
    lw a5, 0(s8)

    .rept 24
    lw zero, 0(s8)
    .endr

    jal t2, .Lindirect_jump
    addi t4, t4, 1
.Lindirect_jump:
    auipc s7, 0
    jalr t2, 12(s7)
    addi t4, t4, 1

    beq gp, gp, .Lcheck_bne
    addi t4, t4, 1
.Lcheck_bne:
    bne gp, t0, .Lcheck_blt
    addi t4, t4, 1
.Lcheck_blt:
    blt gp, t0, .Lcheck_bge
    addi t4, t4, 1
.Lcheck_bge:
    bge t0, gp, .Lcheck_bltu
    addi t4, t4, 1
.Lcheck_bltu:
    bltu t0, gp, .Lcheck_bgeu
    addi t4, t4, 1
.Lcheck_bgeu:
    bgeu gp, t0, .Lwarmup
    addi t4, t4, 1

.Lwarmup:
    addi t5, zero, 24
.Lloop:
    addi t5, t5, -1
    bne t5, zero, .Lloop
    addi zero, zero, 0
    bne t6, zero, .Lfinish_ecall
    ebreak
.Lfinish_ecall:
    ecall

    .size _start, . - _start
