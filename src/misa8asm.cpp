// MISA-8 assembler: assembly source -> machine-code file loaded by misa8sim.
// Usage: misa8asm prog.asm [-o prog.hex]
//   - labels (code and data), .equ constants, errors reported with line numbers
//   - ; or # start a comment.  Sections: .text (default) and .data
//   - .data directives:  .org ADDR     [label:] .byte v1, v2, ...
//   - .equ NAME, value
//   - NOP is ADDI r0,0.  NOP rX is ADDI rX,0 (choose rX per the safe-NOP rule)
#include "isa.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace misa8;

struct Stmt {
    int line;
    bool data;
    std::string text;               // original source (trimmed, comment removed)
    std::string mnem;               // lower-case mnemonic or directive
    std::vector<std::string> ops;   // operands
    int addr;                       // code address (text) or data address (data)
};

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static bool isIdent(const std::string& s) {
    if (s.empty() || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return false;
    for (char c : s) if (!(isalnum((unsigned char)c) || c == '_')) return false;
    return true;
}

static std::string gFile;
static int gErrors = 0;
static void error(int line, const std::string& msg) {
    fprintf(stderr, "%s:%d: error: %s\n", gFile.c_str(), line, msg.c_str());
    gErrors++;
}

static std::map<std::string, long> sym;

static bool number(const std::string& t0, long& v) {
    std::string t = t0;
    bool neg = false;
    if (t.empty()) return false;
    if (t[0] == '-') { neg = true; t = t.substr(1); } else if (t[0] == '+') t = t.substr(1);
    if (t.empty() || !isdigit((unsigned char)t[0])) return false;
    int base = 10;
    if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) { base = 16; t = t.substr(2); }
    else if (t.size() > 2 && t[0] == '0' && (t[1] == 'b' || t[1] == 'B')) { base = 2; t = t.substr(2); }
    char* end;
    v = strtol(t.c_str(), &end, base);
    if (*end) return false;
    if (neg) v = -v;
    return true;
}

// value = number or symbol (label / .equ)
static bool value(int line, const std::string& t, long& v) {
    if (number(t, v)) return true;
    auto it = sym.find(t);
    if (it != sym.end()) { v = it->second; return true; }
    error(line, "undefined symbol or bad number '" + t + "'");
    return false;
}

static bool reg(int line, const std::string& t, int& r) {
    std::string s = lower(t);
    if (s.size() == 2 && s[0] == 'r' && s[1] >= '0' && s[1] <= '3') { r = s[1] - '0'; return true; }
    error(line, "expected a register r0-r3, got '" + t + "'");
    return false;
}

static bool memreg(int line, const std::string& t, int& r) {  // "(rN)"
    if (t.size() >= 4 && t.front() == '(' && t.back() == ')') return reg(line, trim(t.substr(1, t.size() - 2)), r);
    error(line, "expected a register in parentheses like (r2), got '" + t + "'");
    return false;
}

int main(int argc, char** argv) {
    std::string in, out;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "-o" && i + 1 < argc) out = argv[++i];
        else if (in.empty()) in = a;
        else { fprintf(stderr, "usage: misa8asm prog.asm [-o prog.hex]\n"); return 2; }
    }
    if (in.empty()) { fprintf(stderr, "usage: misa8asm prog.asm [-o prog.hex]\n"); return 2; }
    if (out.empty()) out = in.substr(0, in.rfind('.')) + ".hex";
    gFile = in;
    std::ifstream f(in);
    if (!f) { fprintf(stderr, "%s: cannot open file\n", in.c_str()); return 2; }

    // ---------------- pass 1: parse lines, assign addresses, collect symbols ----------------
    std::vector<Stmt> st;
    std::string line;
    int ln = 0, pc = 0, dp = 0;
    bool inData = false;
    while (std::getline(f, line)) {
        ln++;
        size_t c = line.find_first_of(";#");
        if (c != std::string::npos) line = line.substr(0, c);
        line = trim(line);
        if (line.empty()) continue;

        // optional label "name:"
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string lab = trim(line.substr(0, colon));
            if (!isIdent(lab)) { error(ln, "bad label '" + lab + "'"); continue; }
            if (sym.count(lab)) { error(ln, "label '" + lab + "' defined twice"); continue; }
            sym[lab] = inData ? dp : pc;
            line = trim(line.substr(colon + 1));
            if (line.empty()) continue;
        }
        // mnemonic / directive and operands
        size_t sp = line.find_first_of(" \t");
        Stmt s;
        s.line = ln; s.data = inData; s.text = line;
        s.mnem = lower(sp == std::string::npos ? line : line.substr(0, sp));
        std::string rest = sp == std::string::npos ? "" : trim(line.substr(sp));
        if (!rest.empty()) {
            std::stringstream ss(rest);
            std::string t;
            while (std::getline(ss, t, ',')) s.ops.push_back(trim(t));
        }
        if (s.mnem == ".text") { inData = false; continue; }
        if (s.mnem == ".data") { inData = true; continue; }
        if (s.mnem == ".equ") {
            long v;
            if (s.ops.size() != 2 || !isIdent(s.ops[0]) || !number(s.ops[1], v)) { error(ln, ".equ needs NAME, number"); continue; }
            sym[s.ops[0]] = v;
            continue;
        }
        if (inData) {
            if (s.mnem == ".org") {
                long v;
                if (s.ops.size() != 1 || !number(s.ops[0], v) || v < 0 || v > 255) { error(ln, ".org needs an address 0-255"); continue; }
                dp = (int)v;
                continue;
            }
            if (s.mnem == ".byte") {
                s.addr = dp;
                dp += (int)s.ops.size();
                if (dp > 256 || s.ops.empty()) error(ln, ".byte needs values and must stay within data addresses 0-255");
                st.push_back(s);
                continue;
            }
            error(ln, "unknown data directive '" + s.mnem + "'");
            continue;
        }
        s.addr = pc++;
        if (pc > 256) { error(ln, "program longer than 256 instructions"); break; }
        st.push_back(s);
    }

    // ---------------- pass 2: encode ----------------
    std::vector<std::pair<uint16_t, Stmt>> code;
    std::vector<Stmt> data;
    for (auto& s : st) {
        int ln2 = s.line;
        if (s.data) {
            for (auto& o : s.ops) {
                long v;
                if (!value(ln2, o, v)) continue;
                if (v < -128 || v > 255) error(ln2, "byte value out of range -128..255: " + o);
            }
            data.push_back(s);
            continue;
        }
        const std::string& m = s.mnem;
        const auto& o = s.ops;
        int rd = 0, rs = 0;
        long v = 0;
        uint16_t w = 0;
        auto need = [&](size_t n) { if (o.size() != n) { error(ln2, m + " takes " + std::to_string(n) + " operand(s)"); return false; } return true; };
        auto imm6 = [&](const std::string& t, long& val) {
            if (!value(ln2, t, val)) return false;
            if (val < -32 || val > 31) { error(ln2, "immediate " + std::to_string(val) + " does not fit in imm6 (-32..31)"); return false; }
            return true;
        };
        auto branchOff = [&](const std::string& t, long& off) {
            long tgt;
            if (!value(ln2, t, tgt)) return false;
            if (tgt < 0 || tgt > 255) { error(ln2, "branch target out of range"); return false; }
            off = tgt - (s.addr + 1);
            if (off < -32 || off > 31) { error(ln2, "branch to '" + t + "' is " + std::to_string(off) + " instructions away; reach is -32..31"); return false; }
            return true;
        };
        if (m == "halt")      { if (!need(0)) continue; w = 0x000; }
        else if (m == "add")  { if (!need(2) || !reg(ln2, o[0], rd) || !reg(ln2, o[1], rs)) continue; w = (ADD << 8) | (rd << 6) | (rs << 4); }
        else if (m == "shr")  { if (!need(1) || !reg(ln2, o[0], rd)) continue; w = (SHR << 8) | (rd << 6); }
        else if (m == "addi") { if (!need(2) || !reg(ln2, o[0], rd) || !imm6(o[1], v)) continue; w = (ADDI << 8) | (rd << 6) | (v & 0x3F); }
        else if (m == "li")   { if (!need(2) || !reg(ln2, o[0], rd) || !imm6(o[1], v)) continue; w = (LI << 8) | (rd << 6) | (v & 0x3F); }
        else if (m == "ld")   { if (!need(2) || !reg(ln2, o[0], rd) || !memreg(ln2, o[1], rs)) continue; w = (LD << 8) | (rd << 6) | (rs << 4); }
        else if (m == "st")   { if (!need(2) || !memreg(ln2, o[0], rd) || !reg(ln2, o[1], rs)) continue; w = (ST << 8) | (rd << 6) | (rs << 4); }
        else if (m == "bnz")  { if (!need(2) || !reg(ln2, o[0], rd) || !branchOff(o[1], v)) continue; w = (BNZ << 8) | (rd << 6) | (v & 0x3F); }
        else if (m == "bevn") { if (!need(2) || !reg(ln2, o[0], rd) || !branchOff(o[1], v)) continue; w = (BEVN << 8) | (rd << 6) | (v & 0x3F); }
        else if (m == "jal")  { if (!need(1) || !value(ln2, o[0], v)) continue;
                                if (v < 0 || v > 255) { error(ln2, "JAL target out of range 0..255"); continue; }
                                w = (JAL << 8) | (v & 0xFF); }
        else if (m == "jr")   { if (!need(1) || !reg(ln2, o[0], rs)) continue; w = (JR << 8) | (rs << 4); }
        else if (m == "nop")  { if (o.size() > 1) { error(ln2, "NOP takes at most one register operand"); continue; }
                                if (o.size() == 1 && !reg(ln2, o[0], rd)) continue;
                                w = (ADDI << 8) | (rd << 6); }
        else { error(ln2, "unknown instruction '" + s.mnem + "'"); continue; }
        code.push_back({w, s});
    }
    if (gErrors) { fprintf(stderr, "%d error(s); no output written\n", gErrors); return 1; }

    // ---------------- write machine-code file ----------------
    FILE* fo = fopen(out.c_str(), "w");
    if (!fo) { fprintf(stderr, "cannot write %s\n", out.c_str()); return 2; }
    fprintf(fo, "# machine code generated by misa8asm from %s\n.text\n", in.c_str());
    for (auto& cw : code) fprintf(fo, "%03X   # %02X: %s\n", cw.first, cw.second.addr, cw.second.text.c_str());
    if (!data.empty()) fprintf(fo, ".data\n");
    int nbytes = 0;
    for (auto& d : data) {
        fprintf(fo, "0x%02X:", d.addr);
        for (auto& o : d.ops) { long v; value(d.line, o, v); fprintf(fo, " %ld", v & 0xFF); nbytes++; }
        fprintf(fo, "   # %s\n", d.text.c_str());
    }
    fclose(fo);
    printf("%s -> %s: %zu instructions (%zu bits), %d data bytes\n", in.c_str(), out.c_str(), code.size(), code.size() * 12, nbytes);
    return 0;
}
