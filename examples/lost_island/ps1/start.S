# The first code to run on the console, and its interrupts.

    .set noreorder
    .section .start, "ax"
    .globl _start
_start:
    lui   $sp, 0x8020
    addiu $sp, $sp, -0x100   # what is above is for tests: see finished() in hw/machine.hpp
    la    $t0, __bss_start
    la    $t1, __bss_end
1:  sw    $zero, 0($t0)
    addiu $t0, $t0, 4
    sltu  $t2, $t0, $t1
    bnez  $t2, 1b
    nop
    jal   startMachine
    nop
2:  b     2b
    nop

# Copied to 80000080h, where the CPU goes at an exception.
    .text
    .globl exceptionJump
exceptionJump:
    lui   $k0, %hi(onException)
    addiu $k0, $k0, %lo(onException)
    jr    $k0
    nop

    .set noat
onException:
    la    $k0, interruptFrame
    sw    $at, 0($k0)
    sw    $v0, 4($k0)
    sw    $v1, 8($k0)
    sw    $a0, 12($k0)
    sw    $a1, 16($k0)
    sw    $a2, 20($k0)
    sw    $a3, 24($k0)
    sw    $t0, 28($k0)
    sw    $t1, 32($k0)
    sw    $t2, 36($k0)
    sw    $t3, 40($k0)
    sw    $t4, 44($k0)
    sw    $t5, 48($k0)
    sw    $t6, 52($k0)
    sw    $t7, 56($k0)
    sw    $t8, 60($k0)
    sw    $t9, 64($k0)
    sw    $ra, 68($k0)
    sw    $sp, 72($k0)
    mfhi  $t0
    mflo  $t1
    sw    $t0, 76($k0)
    sw    $t1, 80($k0)
    mfc0  $a1, $14
    mfc0  $a0, $13
    sw    $a1, 84($k0)
    la    $sp, interruptStackEnd - 24
    jal   handleException
    nop
    # The address to go on from comes back in v0.
    la    $k0, interruptFrame
    sw    $v0, 84($k0)
    lw    $t0, 76($k0)
    lw    $t1, 80($k0)
    nop
    mthi  $t0
    mtlo  $t1
    lw    $at, 0($k0)
    lw    $v0, 4($k0)
    lw    $v1, 8($k0)
    lw    $a0, 12($k0)
    lw    $a1, 16($k0)
    lw    $a2, 20($k0)
    lw    $a3, 24($k0)
    lw    $t0, 28($k0)
    lw    $t1, 32($k0)
    lw    $t2, 36($k0)
    lw    $t3, 40($k0)
    lw    $t4, 44($k0)
    lw    $t5, 48($k0)
    lw    $t6, 52($k0)
    lw    $t7, 56($k0)
    lw    $t8, 60($k0)
    lw    $t9, 64($k0)
    lw    $ra, 68($k0)
    lw    $sp, 72($k0)
    lw    $k0, 84($k0)
    nop
    jr    $k0
    rfe

    .globl flushCache
flushCache:                     # the kernel does it, A0h:44h
    li    $t2, 0xA0
    jr    $t2
    li    $t1, 0x44

    .bss
    .align 3
interruptFrame:
    .space 96
interruptStack:
    .space 2048
interruptStackEnd:
