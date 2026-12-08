# MISA-8: simulator, assembler and benchmarks (EECE.4821 Final Project)

MISA-8 is a 12-bit-instruction, 8-bit-data load/store ISA with 4 registers, 11 instructions, a 5-stage
pipeline with **no hazard hardware** (software rules: NOPs and one branch delay slot).
Everything here is my own C++17 code (no simulator framework).

## Build

    make            # builds ./misa8sim (simulator) and ./misa8asm (assembler); needs g++ with C++17
    make test       # runs ./run_all.sh and ./tests/random_test.sh

## Run a benchmark (exact commands)

    ./misa8sim programs/b1_array_sum.hex     --mode functional
    ./misa8sim programs/b1_array_sum.hex     --mode pipeline
    ./misa8sim programs/b1_array_sum.hex     --mode pipeline --trace
    ./misa8sim programs/b1_array_sum.hex     --check          # functional + pipeline, compares them (S6)

Same for the other programs: `programs/b2_multiply.hex`, `programs/b3_function_call.hex`,
`programs/b4_bit_reverse.hex`. `./run_all.sh` regenerates everything in `output/`.

### Simulator options

| Option | Meaning |
|---|---|
| `--mode functional` | one whole instruction at a time, no pipeline (the reference) |
| `--mode pipeline` | cycle-by-cycle 5-stage pipeline (default) |
| `--trace` | print the pipeline diagram: one row per cycle, a column per stage, `bubble` for empty stages |
| `--check` | run both modes, print both summaries and `SELF-CHECK: PASS/FAIL` (exit code 0 / 1) |
| `--set ADDR=V[,V...]` | override initial data memory, e.g. `--set 0x0A=6,7` (this is how inputs are changed) |
| `--max-cycles N` | safety limit against infinite loops |

At HALT it prints the final registers, every data-memory address that was initialised/read/written,
the cycle count, instructions retired and CPI. In functional mode cycles = instructions (ideal).

## Where each benchmark keeps its input and result

| Benchmark | Input (data memory) | Result | Test data |
|---|---|---|---|
| B1 array sum | `0x01`-`0x08` | r0 and `0x09` | 3,14,7,0,15,9,2,11 -> 61 |
| B2 multiply | `0x0A` = a, `0x0B` = b | r2 and `0x0C` | 13 x 11 -> 143 |
| B3 a*b+c*d | `0x10`..`0x13` = a,b,c,d; temp `0x14` | r2 and `0x15` | 6,7,5,9 -> 87 |
| B4 bit reversal | `0x18` = x | r1 and `0x19` | 0x35 -> 0xAC (172) |

Examples with new inputs:

    ./misa8sim programs/b2_multiply.hex      --check --set 0x0A=15,15       # 225 at 0x0C
    ./misa8sim programs/b1_array_sum.hex     --check --set 0x01=1,2,3,4,5,6,7,8
    ./misa8sim programs/b3_function_call.hex --check --set 0x10=11,11,11,11 # 242 at 0x15
    ./misa8sim programs/b4_bit_reverse.hex   --check --set 0x18=0x80        # 1 at 0x19

You can also edit the `.data` section of a `.hex` file directly.

## Program file format (`.hex`, S1)

Text, one item per line, `#` or `;` starts a comment, blank lines allowed.

    .text            # machine code section (default); one 12-bit instruction per line
    48A              #   hex (1-3 digits, optional 0x), or 0b010010001010 in binary
    ...
    .data            # initial data memory
    0x01: 3 14 7 0 15 9 2 11     # "address: values" (decimal or 0x hex; bytes at consecutive addresses)

Instructions load at addresses 0, 1, 2, ...; memory that is not loaded reads as HALT (0x000).

## Assembler (extra credit)

    ./misa8asm programs/b2_multiply.asm -o programs/b2_multiply.hex

* Labels for code and data (`name:`), `.equ NAME, value`, comments with `;` or `#`.
* `.data` section: `.org ADDR`, `[label:] .byte v1, v2, ...`; `.text` section for code.
* Instructions: `HALT`, `ADD rd,rs`, `SHR rd`, `ADDI rd,imm`, `LI rd,imm`, `LD rd,(rs)`, `ST (rd),rs`,
  `BNZ rd,label`, `BEVN rd,label`, `JAL label`, `JR rs`; pseudo `NOP` = `ADDI r0,0`, and `NOP rX` = `ADDI rX,0`.
* Errors are reported as `file:line: error: ...` (bad register, immediate outside -32..31, branch out of
  reach, undefined or duplicate labels, unknown instruction) and no output is written.
* Prints the static size, e.g. `22 instructions (264 bits)`.

## Hazard rules the programs follow (no hazard hardware, 4821)

1. **Data hazards:** a consumer must be at least **3 instructions after** its producer (two independent
   instructions or NOPs between), because the register file writes in the first half of WB and reads
   in the second half of ID. This holds for loads too.
2. **Control hazards:** branches, `JAL` and `JR` resolve in ID, so there is exactly **one delay slot**
   that always executes. The branch condition is evaluated before the delay slot runs. The delay slot
   must not hold a branch, jump or HALT (the simulator reports an error).
3. **Safe NOP rule:** `NOP` is `ADDI rx,0`. Without forwarding it reads rx early and writes it back, so
   rx must not be written by either of the 2 instructions just before it (use r0 by default).
   `--check` fails if a program breaks these rules and the results differ.

## Tests

`./tests/random_test.sh` runs new random inputs through all four benchmarks (every B2 input pair, every
B4 byte, 200 random B1 arrays, 300 random B3 sets) and compares with an independent answer computed in
bash, in both modes, plus the functional-vs-pipeline comparison.

## Layout

    src/isa.h            opcodes, decoder, control signals, disassembler (shared)
    src/misa8sim.cpp     simulator (functional + pipeline + trace + self-check)
    src/misa8asm.cpp     assembler
    programs/            b1..b4: .asm and assembled .hex
    examples/            add12_16.asm: a tiny "add 12 + 16" example
    output/              simulator output for every benchmark in both modes, traces, scorecard
    run_all.sh  tests/   scripts
