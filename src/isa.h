// MISA-8 shared definitions: opcodes, decoding, control signals, disassembly.
// 8-bit data, 12-bit fixed instructions, 4 registers, 11 instructions.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace misa8 {

enum Op : uint8_t { HALT = 0, ADD = 1, SHR = 2, ADDI = 3, LI = 4, LD = 5,
                    ST = 6, BNZ = 7, BEVN = 8, JAL = 9, JR = 10 };

struct Instr {
    uint16_t word;
    uint8_t op, rd, rs, addr;
    int8_t imm;  // sign-extended imm6
};

inline int8_t sext6(unsigned v) { return (v & 0x20) ? (int8_t)((int)v - 64) : (int8_t)v; }

// Format: op[11:8] rd[7:6] rs[5:4] 0000[3:0]   (R)
//         op[11:8] rd[7:6] imm6[5:0]            (I)
//         op[11:8] addr[7:0]                    (J)
inline Instr decode(uint16_t w) {
    Instr i;
    w &= 0xFFF;
    i.word = w;
    i.op = (uint8_t)(w >> 8);
    i.rd = (w >> 6) & 3;
    i.rs = (w >> 4) & 3;
    i.addr = (uint8_t)(w & 0xFF);
    i.imm = sext6(w & 0x3F);
    return i;
}

inline bool validOp(uint8_t op) { return op <= JR; }
inline bool isControl(uint8_t op) { return op == BNZ || op == BEVN || op == JAL || op == JR; }

// ---- Control signals produced in ID and carried down the pipeline ----
enum AluOp : uint8_t { A_NONE, A_ADD, A_SHR, A_ADDI, A_PASS_IMM, A_PASS_A, A_PASS_B, A_PASS_LINK };

struct Ctrl {
    bool regWrite = false;   // write the register file in WB
    bool memRead = false;    // LD
    bool memWrite = false;   // ST
    bool memToReg = false;   // WB mux: 1 = memory data, 0 = ALU result
    bool linkDst = false;    // destination is r3 (JAL) instead of the rd field
    AluOp alu = A_NONE;
};

inline Ctrl controlFor(uint8_t op) {
    Ctrl c;
    switch (op) {
    case ADD:  c.regWrite = true; c.alu = A_ADD; break;
    case SHR:  c.regWrite = true; c.alu = A_SHR; break;
    case ADDI: c.regWrite = true; c.alu = A_ADDI; break;
    case LI:   c.regWrite = true; c.alu = A_PASS_IMM; break;
    case LD:   c.regWrite = true; c.memRead = true; c.memToReg = true; c.alu = A_PASS_B; break;
    case ST:   c.memWrite = true; c.alu = A_PASS_A; break;
    case JAL:  c.regWrite = true; c.linkDst = true; c.alu = A_PASS_LINK; break;
    default: break;  // HALT, BNZ, BEVN, JR: nothing after ID
    }
    return c;
}

inline const char* aluName(AluOp a) {
    switch (a) {
    case A_ADD: return "ADD(A+B)"; case A_SHR: return "SHR(A>>1)"; case A_ADDI: return "ADD(A+imm)";
    case A_PASS_IMM: return "PASS imm"; case A_PASS_A: return "PASS A"; case A_PASS_B: return "PASS B";
    case A_PASS_LINK: return "PASS link"; default: return "-";
    }
}

inline const char* mnemonic(uint8_t op) {
    static const char* n[] = {"HALT", "ADD", "SHR", "ADDI", "LI", "LD", "ST", "BNZ", "BEVN", "JAL", "JR"};
    return validOp(op) ? n[op] : "???";
}

inline std::string disasm(uint16_t w) {
    Instr i = decode(w);
    char b[48];
    switch (i.op) {
    case HALT: return "HALT";
    case ADD:  snprintf(b, sizeof b, "ADD r%d,r%d", i.rd, i.rs); break;
    case SHR:  snprintf(b, sizeof b, "SHR r%d", i.rd); break;
    case ADDI: if (i.imm == 0) return "NOP";
               snprintf(b, sizeof b, "ADDI r%d,%d", i.rd, i.imm); break;
    case LI:   snprintf(b, sizeof b, "LI r%d,%d", i.rd, i.imm); break;
    case LD:   snprintf(b, sizeof b, "LD r%d,(r%d)", i.rd, i.rs); break;
    case ST:   snprintf(b, sizeof b, "ST (r%d),r%d", i.rd, i.rs); break;
    case BNZ:  snprintf(b, sizeof b, "BNZ r%d,%+d", i.rd, i.imm); break;
    case BEVN: snprintf(b, sizeof b, "BEVN r%d,%+d", i.rd, i.imm); break;
    case JAL:  snprintf(b, sizeof b, "JAL 0x%02X", i.addr); break;
    case JR:   snprintf(b, sizeof b, "JR r%d", i.rs); break;
    default:   snprintf(b, sizeof b, "??? 0x%03X", i.word); break;
    }
    return b;
}

}  // namespace misa8
