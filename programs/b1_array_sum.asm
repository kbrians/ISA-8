; B1: sum of 8 unsigned values (each 0..15), array at data addresses 1..8.
; Input : data memory 0x01..0x08          Result: r0 and data memory 0x09
; Pointer p counts 8..1 so the loop ends when p reaches 0 (BNZ).
; Pipeline-safe: consumers are >= 3 instructions after producers, one delay slot,
; NOPs use r3 (never written in this program), so the safe-NOP rule holds.
        .data
        .org 1
array:  .byte 3, 14, 7, 0, 15, 9, 2, 11       ; test data -> sum 61
        .equ SUM, 9
        .text
        LI   r2, 8            ; p = 8
        LI   r0, 0            ; sum = 0
        NOP  r3               ; spacing so LD may read r2
loop:   LD   r1, (r2)         ; r1 = A[p]
        ADDI r2, -1           ; p = p - 1
        NOP  r3               ; spacing: BNZ needs r2 three instructions after ADDI
        NOP  r3
        BNZ  r2, loop         ; repeat while p != 0
        ADD  r0, r1           ; DELAY SLOT: sum += r1 (always executes, incl. last element)
        LI   r2, SUM          ; r2 = &sum
        NOP  r3
        NOP  r3
        ST   (r2), r0         ; M[9] = sum
        HALT
