; B3: a*b + c*d (each 0..11) by calling mul twice from two different call sites.
; Inputs: data 0x10=a 0x11=b 0x12=c 0x13=d     Temp: 0x14 (a*b)     Result: r2 and data 0x15
; Calling convention: args r0=a, r1=b; result r2; JAL saves return address in r3; no nesting, no stack.
; The first product is saved to data memory 0x14 because mul clobbers r0,r1,r2.
        .data
        .org 0x10
in_a:   .byte 6, 7, 5, 9              ; a, b, c, d : 6*7 + 5*9 = 87
        .equ TMP, 0x14
        .equ RES, 0x15
        .text
        LI   r2, 0x10         ; &a
        LI   r1, 0x11         ; &b
        NOP  r0
        LD   r0, (r2)         ; a
        LD   r1, (r1)         ; b
        JAL  mul              ; call site 1
        NOP  r0               ; DELAY SLOT
        LI   r0, TMP          ; (return lands here) r0 = &temp
        NOP  r3
        NOP  r2
        ST   (r0), r2         ; M[TMP] = a*b
        LI   r2, 0x12         ; &c
        LI   r1, 0x13         ; &d
        NOP  r0
        LD   r0, (r2)         ; c
        LD   r1, (r1)         ; d
        JAL  mul              ; call site 2
        NOP  r0               ; DELAY SLOT
        LI   r0, TMP          ; (return lands here) r0 = &temp
        LI   r1, RES          ; r1 = &result
        NOP  r3
        LD   r0, (r0)         ; r0 = a*b (saved)
        NOP  r2
        NOP  r3
        ADD  r2, r0           ; r2 = c*d + a*b
        NOP  r0
        NOP  r3
        ST   (r1), r2         ; M[RES] = result
        HALT
mul:    LI   r2, 0            ; p = 0
loop:   BEVN r1, skip
        SHR  r1               ; DELAY SLOT: b >>= 1
        ADD  r2, r0           ; p += a
skip:   ADD  r0, r0           ; a <<= 1
        NOP  r3
        BNZ  r1, loop
        NOP  r0               ; DELAY SLOT
        JR   r3
        NOP  r0               ; DELAY SLOT
