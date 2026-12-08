; B4: reverse the bits of a byte (y = bitreverse(x)).  Shows the strength of ADD rd,rd (shift left),
; SHR and the fused bit-test branch BEVN (no AND/compare needed); weakness: a separate counter register.
; Input: data 0x18 = x        Result: r1 and data 0x19
        .data
        .org 0x18
in_x:   .byte 0x35                    ; 00110101 -> 10101100 = 0xAC = 172
        .equ OUT, 0x19
        .text
        LI   r3, in_x         ; &x
        LI   r1, 0            ; y = 0
        LI   r2, 8            ; count = 8
        LD   r0, (r3)         ; x
        NOP  r3
loop:   ADD  r1, r1           ; y = y << 1
        BEVN r0, skip         ; if lowest bit of x is 0, skip the +1
        SHR  r0               ; DELAY SLOT: x = x >> 1 (BEVN tested the old x)
        ADDI r1, 1            ; lowest bit was 1: y = y + 1
skip:   ADDI r2, -1           ; count--
        NOP  r3
        NOP  r1
        BNZ  r2, loop
        NOP  r0               ; DELAY SLOT
        LI   r3, OUT
        NOP  r2
        NOP  r0
        ST   (r3), r1         ; M[0x19] = y
        HALT
