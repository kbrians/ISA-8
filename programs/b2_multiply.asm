; B2: unsigned multiply a*b (a,b in 0..15) by shift-and-add, as a subroutine "mul".
; Inputs: data 0x0A = a, 0x0B = b        Result: r2 and data memory 0x0C
; mul: a = r0, b = r1, product = r2, return address = r3 (JAL), clobbers r0,r1,r2.
        .data
        .org 0x0A
in_a:   .byte 13                      ; test data 13 * 11 = 143
in_b:   .byte 11
        .equ PROD, 0x0C
        .text
        LI   r2, in_a         ; r2 = &a
        LI   r1, in_b         ; r1 = &b
        NOP  r0
        LD   r0, (r2)         ; r0 = a
        LD   r1, (r1)         ; r1 = b
        JAL  mul
        NOP  r0               ; DELAY SLOT
        LI   r0, PROD         ; r0 = &product   (return lands here, r3 = PC+2)
        NOP  r1
        NOP  r1
        ST   (r0), r2         ; M[0x0C] = product
        HALT
mul:    LI   r2, 0            ; p = 0
loop:   BEVN r1, skip         ; if b is even skip the add (tests b BEFORE the delay slot runs)
        SHR  r1               ; DELAY SLOT: b = b >> 1
        ADD  r2, r0           ; b was odd: p += a
skip:   ADD  r0, r0           ; a = a << 1
        NOP  r3               ; spacing: SHR r1 -> BNZ r1 on the even path
        BNZ  r1, loop         ; repeat while b != 0
        NOP  r0               ; DELAY SLOT
        JR   r3               ; return
        NOP  r0               ; DELAY SLOT
