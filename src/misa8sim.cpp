// MISA-8 simulator: functional mode and cycle-by-cycle 5-stage pipeline mode.
// Usage: see README.md.   Build: make
#include "isa.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace misa8;

// ------------------------------------------------------------------ program
struct Program {
    uint16_t im[256];
    uint8_t dm[256];
    bool dmInit[256];
    int nText = 0;
    Program() {
        for (int i = 0; i < 256; i++) { im[i] = 0x000; dm[i] = 0; dmInit[i] = false; }  // unloaded = HALT
    }
};

struct State {
    uint8_t R[4];
    uint8_t M[256];
    bool used[256];  // address initialised, read or written
    State() { memset(R, 0, sizeof R); memset(M, 0, sizeof M); memset(used, 0, sizeof used); }
};

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static bool parseNum(const std::string& t, long& v) {
    if (t.empty()) return false;
    char* end = nullptr;
    std::string s = t;
    bool neg = false;
    if (s[0] == '-') { neg = true; s = s.substr(1); } else if (s[0] == '+') s = s.substr(1);
    if (s.empty()) return false;
    int base = 10;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s = s.substr(2); }
    else if (s.size() > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) { base = 2; s = s.substr(2); }
    v = strtol(s.c_str(), &end, base);
    if (*end != '\0') return false;
    if (neg) v = -v;
    return true;
}

// Program file format (see README):
//   # comment            .text   .data
//   .text: one instruction per line, 1-3 hex digits (optional 0x) or 0b + 12 binary digits
//   .data: "addr: v v v ..."  (decimal or 0x hex; values 0..255 or -128..-1)
static bool loadProgram(const std::string& path, Program& P, std::string& err) {
    std::ifstream f(path);
    if (!f) { err = path + ": cannot open file"; return false; }
    std::string line;
    int ln = 0, addr = 0;
    bool inData = false;
    char buf[256];
    while (std::getline(f, line)) {
        ln++;
        size_t c = line.find_first_of("#;");
        if (c != std::string::npos) line = line.substr(0, c);
        line = trim(line);
        if (line.empty()) continue;
        if (line == ".text") { inData = false; continue; }
        if (line == ".data") { inData = true; continue; }
        std::istringstream ss(line);
        std::vector<std::string> tok;
        std::string t;
        while (ss >> t) tok.push_back(t);
        if (!inData) {
            if (tok.size() != 1) { snprintf(buf, sizeof buf, "%s:%d: expected one instruction per line", path.c_str(), ln); err = buf; return false; }
            long v;
            std::string s = tok[0];
            bool ok;
            if (s.size() > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) ok = parseNum(s, v) && s.size() <= 14;
            else {
                if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
                ok = !s.empty() && s.size() <= 3;
                for (char ch : s) if (!isxdigit((unsigned char)ch)) ok = false;
                if (ok) v = strtol(s.c_str(), nullptr, 16);
            }
            if (!ok || v < 0 || v > 0xFFF) { snprintf(buf, sizeof buf, "%s:%d: bad instruction word '%s'", path.c_str(), ln, tok[0].c_str()); err = buf; return false; }
            if (addr > 255) { snprintf(buf, sizeof buf, "%s:%d: program longer than 256 instructions", path.c_str(), ln); err = buf; return false; }
            P.im[addr++] = (uint16_t)v;
            P.nText = addr;
        } else {
            if (tok.empty() || tok[0].back() != ':') { snprintf(buf, sizeof buf, "%s:%d: data line must start with 'addr:'", path.c_str(), ln); err = buf; return false; }
            long a;
            if (!parseNum(tok[0].substr(0, tok[0].size() - 1), a) || a < 0 || a > 255) { snprintf(buf, sizeof buf, "%s:%d: bad data address", path.c_str(), ln); err = buf; return false; }
            for (size_t k = 1; k < tok.size(); k++, a++) {
                long v;
                if (!parseNum(tok[k], v) || v < -128 || v > 255 || a > 255) { snprintf(buf, sizeof buf, "%s:%d: bad data value '%s'", path.c_str(), ln, tok[k].c_str()); err = buf; return false; }
                P.dm[a] = (uint8_t)v;
                P.dmInit[a] = true;
            }
        }
    }
    return true;
}

// --set ADDR=V[,V,...] overrides initial data memory (used to change inputs without editing the file)
static bool applySet(Program& P, const std::string& spec, std::string& err) {
    size_t eq = spec.find('=');
    long a;
    if (eq == std::string::npos || !parseNum(spec.substr(0, eq), a) || a < 0 || a > 255) { err = "bad --set '" + spec + "' (use ADDR=V[,V...])"; return false; }
    std::stringstream ss(spec.substr(eq + 1));
    std::string t;
    while (std::getline(ss, t, ',')) {
        long v;
        if (!parseNum(trim(t), v) || v < -128 || v > 255 || a > 255) { err = "bad --set value in '" + spec + "'"; return false; }
        P.dm[a] = (uint8_t)v;
        P.dmInit[a] = true;
        a++;
    }
    return true;
}

static void initState(State& s, const Program& P) {
    for (int a = 0; a < 256; a++) { s.M[a] = P.dm[a]; s.used[a] = P.dmInit[a]; }
}

// ------------------------------------------------------------------ results
struct Result {
    State s;
    uint64_t cycles = 0, retired = 0;
    bool ok = true;
    std::string err;
};

static void fail(Result& r, const char* fmt, int a = 0, int b = 0) {
    char buf[200];
    snprintf(buf, sizeof buf, fmt, a, b);
    r.ok = false;
    r.err = buf;
}

// ------------------------------------------------------------------ functional mode
static void execSimple(State& s, const Instr& i) {
    switch (i.op) {
    case ADD:  s.R[i.rd] = (uint8_t)(s.R[i.rd] + s.R[i.rs]); break;
    case SHR:  s.R[i.rd] = (uint8_t)(s.R[i.rd] >> 1); break;
    case ADDI: s.R[i.rd] = (uint8_t)(s.R[i.rd] + i.imm); break;
    case LI:   s.R[i.rd] = (uint8_t)i.imm; break;
    case LD:   { uint8_t a = s.R[i.rs]; s.used[a] = true; s.R[i.rd] = s.M[a]; break; }
    case ST:   { uint8_t a = s.R[i.rd]; s.used[a] = true; s.M[a] = s.R[i.rs]; break; }
    default: break;
    }
}

static Result runFunctional(const Program& P, uint64_t maxSteps) {
    Result r;
    initState(r.s, P);
    State& s = r.s;
    uint8_t pc = 0;
    while (true) {
        if (r.retired >= maxSteps) { fail(r, "functional run exceeded the instruction limit (infinite loop?)"); return r; }
        Instr i = decode(P.im[pc]);
        if (!validOp(i.op)) { fail(r, "illegal opcode at address 0x%02X", pc); return r; }
        if (i.op == HALT) { r.retired++; break; }
        if (isControl(i.op)) {
            bool taken = false;
            uint8_t target = 0;
            switch (i.op) {
            case BNZ:  taken = s.R[i.rd] != 0;         target = (uint8_t)(pc + 1 + i.imm); break;
            case BEVN: taken = (s.R[i.rd] & 1) == 0;   target = (uint8_t)(pc + 1 + i.imm); break;
            case JAL:  taken = true; target = i.addr;  s.R[3] = (uint8_t)(pc + 2); break;
            case JR:   taken = true; target = s.R[i.rs]; break;
            }
            r.retired++;
            Instr d = decode(P.im[(uint8_t)(pc + 1)]);  // delay slot: always executes
            if (!validOp(d.op) || isControl(d.op) || d.op == HALT) { fail(r, "branch, jump, HALT or illegal opcode in the delay slot of address 0x%02X", pc); return r; }
            execSimple(s, d);
            r.retired++;
            pc = taken ? target : (uint8_t)(pc + 2);
        } else {
            execSimple(s, i);
            r.retired++;
            pc++;
        }
    }
    r.cycles = r.retired;  // ideal: one instruction per step, no pipeline
    return r;
}

// ------------------------------------------------------------------ pipeline mode
struct IFID  { bool valid = false; uint16_t word = 0; uint8_t pc = 0; };
struct IDEX  { bool valid = false; uint16_t word = 0; uint8_t pc = 0; Ctrl c; uint8_t dest = 0, A = 0, B = 0, link = 0; int8_t imm = 0; };
struct EXMEM { bool valid = false; uint16_t word = 0; uint8_t pc = 0; Ctrl c; uint8_t dest = 0, alu = 0, storeData = 0; };
struct MEMWB { bool valid = false; uint16_t word = 0; uint8_t pc = 0; Ctrl c; uint8_t dest = 0, alu = 0, mem = 0; };

static int gTextEnd = 256;  // first address past the loaded program

static std::string cellText(bool valid, uint8_t pc, uint16_t word) {
    if (!valid) return "bubble";
    if (pc >= gTextEnd) return "(no code)";  // unloaded memory reads as HALT
    char b[64];
    snprintf(b, sizeof b, "%02X %s", pc, disasm(word).c_str());
    return b;
}

static Result runPipeline(const Program& P, uint64_t maxCycles, bool trace) {
    Result r;
    initState(r.s, P);
    State& s = r.s;
    IFID ifid, nifid;
    IDEX idex, nidex;
    EXMEM exmem, nexmem;
    MEMWB memwb, nmemwb;
    uint8_t pc = 0;
    bool delayPending = false;
    if (trace) printf("cyc | %-16s| %-16s| %-16s| %-16s| %-16s| notes\n", "IF", "ID", "EX", "MEM", "WB");

    while (true) {
        r.cycles++;
        if (r.cycles > maxCycles) { fail(r, "pipeline run exceeded the cycle limit (infinite loop?)"); return r; }
        char note[160] = "";
        std::string fetched = cellText(true, pc, P.im[pc]);
        std::string cID = cellText(ifid.valid, ifid.pc, ifid.word), cEX = cellText(idex.valid, idex.pc, idex.word),
                    cMEM = cellText(exmem.valid, exmem.pc, exmem.word), cWB = cellText(memwb.valid, memwb.pc, memwb.word);
        auto printRow = [&]() {
            if (trace) printf("%3llu | %-16s| %-16s| %-16s| %-16s| %-16s| %s\n", (unsigned long long)r.cycles, fetched.c_str(),
                              cID.c_str(), cEX.c_str(), cMEM.c_str(), cWB.c_str(), note);
        };

        // ---- WB: write the register file in the first half of the cycle ----
        bool halted = false;
        if (memwb.valid) {
            r.retired++;
            if (decode(memwb.word).op == HALT) halted = true;
            else if (memwb.c.regWrite) {
                uint8_t v = memwb.c.memToReg ? memwb.mem : memwb.alu;
                s.R[memwb.dest] = v;
                snprintf(note + strlen(note), sizeof note - strlen(note), "wb r%d=0x%02X ", memwb.dest, v);
            }
        }
        if (halted) {  // HALT retires: nothing behind it may commit
            snprintf(note, sizeof note, "HALT retires");
            printRow();
            break;
        }

        // ---- MEM ----
        nmemwb = MEMWB();
        if (exmem.valid) {
            nmemwb.valid = true; nmemwb.word = exmem.word; nmemwb.pc = exmem.pc; nmemwb.c = exmem.c;
            nmemwb.dest = exmem.dest; nmemwb.alu = exmem.alu;
            if (exmem.c.memRead)  { s.used[exmem.alu] = true; nmemwb.mem = s.M[exmem.alu]; }
            if (exmem.c.memWrite) { s.used[exmem.alu] = true; s.M[exmem.alu] = exmem.storeData; }
        }

        // ---- EX ----
        nexmem = EXMEM();
        if (idex.valid) {
            nexmem.valid = true; nexmem.word = idex.word; nexmem.pc = idex.pc; nexmem.c = idex.c;
            nexmem.dest = idex.dest; nexmem.storeData = idex.B;
            switch (idex.c.alu) {
            case A_ADD:       nexmem.alu = (uint8_t)(idex.A + idex.B); break;
            case A_SHR:       nexmem.alu = (uint8_t)(idex.A >> 1); break;
            case A_ADDI:      nexmem.alu = (uint8_t)(idex.A + idex.imm); break;
            case A_PASS_IMM:  nexmem.alu = (uint8_t)idex.imm; break;
            case A_PASS_A:    nexmem.alu = idex.A; break;
            case A_PASS_B:    nexmem.alu = idex.B; break;
            case A_PASS_LINK: nexmem.alu = idex.link; break;
            default: break;
            }
        }

        // ---- ID: decode, read registers (after WB), resolve branches ----
        nidex = IDEX();
        bool redirect = false;
        uint8_t target = 0;
        if (ifid.valid) {
            Instr i = decode(ifid.word);
            if (!validOp(i.op)) { fail(r, "illegal opcode at address 0x%02X", ifid.pc); return r; }
            if (delayPending && (isControl(i.op) || i.op == HALT)) { fail(r, "branch, jump or HALT in a delay slot at address 0x%02X", ifid.pc); return r; }
            delayPending = false;
            nidex.valid = true; nidex.word = ifid.word; nidex.pc = ifid.pc;
            nidex.c = controlFor(i.op);
            nidex.dest = nidex.c.linkDst ? 3 : i.rd;
            nidex.A = s.R[i.rd]; nidex.B = s.R[i.rs]; nidex.imm = i.imm;
            nidex.link = (uint8_t)(ifid.pc + 2);
            bool taken = false;
            switch (i.op) {
            case BNZ:  taken = s.R[i.rd] != 0;       target = (uint8_t)(ifid.pc + 1 + i.imm); break;
            case BEVN: taken = (s.R[i.rd] & 1) == 0; target = (uint8_t)(ifid.pc + 1 + i.imm); break;
            case JAL:  taken = true; target = i.addr; break;
            case JR:   taken = true; target = s.R[i.rs]; break;
            default: break;
            }
            if (isControl(i.op)) {
                delayPending = true;
                if (taken) { redirect = true; snprintf(note + strlen(note), sizeof note - strlen(note), "%s taken->0x%02X (delay slot fetched) ", mnemonic(i.op), target); }
                else snprintf(note + strlen(note), sizeof note - strlen(note), "%s not taken ", mnemonic(i.op));
            }
        }

        // ---- IF: fetch; a redirect from ID applies to the NEXT fetch (one delay slot) ----
        nifid = IFID();
        nifid.valid = true; nifid.word = P.im[pc]; nifid.pc = pc;
        uint8_t npc = redirect ? target : (uint8_t)(pc + 1);

        printRow();

        // ---- clock edge: copy next into current all at once ----
        ifid = nifid; idex = nidex; exmem = nexmem; memwb = nmemwb; pc = npc;
    }
    return r;
}

// ------------------------------------------------------------------ output
static void printSummary(const char* title, const Result& r, const Program& P, bool pipeline) {
    printf("=== %s ===\n", title);
    printf("Registers:\n");
    for (int i = 0; i < 4; i++) printf("  r%d = 0x%02X (%3d)%s\n", i, r.s.R[i], r.s.R[i], i == 3 ? "  (link)" : "");
    printf("Data memory (addresses initialised, read or written):\n");
    int n = 0;
    for (int a = 0; a < 256; a++) if (r.s.used[a]) { printf("  M[0x%02X] = 0x%02X (%3d)\n", a, r.s.M[a], r.s.M[a]); n++; }
    if (!n) printf("  (none)\n");
    printf("Cycles: %llu%s\n", (unsigned long long)r.cycles, pipeline ? "" : "  (functional mode: ideal, one per instruction)");
    printf("Instructions retired: %llu\n", (unsigned long long)r.retired);
    printf("CPI: %.3f\n", r.retired ? (double)r.cycles / (double)r.retired : 0.0);
    (void)P;
}

static void usage() {
    printf("usage: misa8sim <program.hex> [options]\n"
           "  --mode functional|pipeline   run one mode (default: pipeline)\n"
           "  --trace                      print the pipeline diagram (pipeline mode)\n"
           "  --check                      run BOTH modes and compare registers and memory (S6)\n"
           "  --set ADDR=V[,V,...]         override initial data memory (change benchmark inputs)\n"
           "  --max-cycles N               safety limit (default 1000000)\n");
}

int main(int argc, char** argv) {
    std::string path, mode = "pipeline";
    bool trace = false, check = false;
    uint64_t maxc = 1000000;
    std::vector<std::string> sets;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (a == "--trace") trace = true;
        else if (a == "--check") check = true;
        else if (a == "--set" && i + 1 < argc) sets.push_back(argv[++i]);
        else if (a == "--max-cycles" && i + 1 < argc) maxc = strtoull(argv[++i], nullptr, 10);
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (a[0] != '-' && path.empty()) path = a;
        else { fprintf(stderr, "unknown option '%s'\n", a.c_str()); usage(); return 2; }
    }
    if (path.empty() || (mode != "functional" && mode != "pipeline")) { usage(); return 2; }

    Program P;
    std::string err;
    if (!loadProgram(path, P, err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
    gTextEnd = P.nText;
    for (auto& sp : sets) if (!applySet(P, sp, err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }

    if (check) {
        Result f = runFunctional(P, maxc);
        if (!f.ok) { fprintf(stderr, "functional: %s\n", f.err.c_str()); return 1; }
        Result p = runPipeline(P, maxc, trace);
        if (!p.ok) { fprintf(stderr, "pipeline: %s\n", p.err.c_str()); return 1; }
        printSummary("functional mode", f, P, false);
        printf("\n");
        printSummary("pipeline mode", p, P, true);
        bool same = memcmp(f.s.R, p.s.R, 4) == 0 && memcmp(f.s.M, p.s.M, 256) == 0;
        printf("\nSELF-CHECK: %s (registers and data memory %s between functional and pipeline mode)\n", same ? "PASS" : "FAIL", same ? "identical" : "differ");
        if (same) printf("Pipeline cost vs functional: %llu extra cycles (pipeline fill + drain)\n",
                         (unsigned long long)(p.cycles - f.cycles));
        return same ? 0 : 1;
    }
    if (mode == "functional") {
        Result f = runFunctional(P, maxc);
        if (!f.ok) { fprintf(stderr, "error: %s\n", f.err.c_str()); return 1; }
        printSummary("functional mode", f, P, false);
    } else {
        Result p = runPipeline(P, maxc, trace);
        if (!p.ok) { fprintf(stderr, "error: %s\n", p.err.c_str()); return 1; }
        if (trace) printf("\n");
        printSummary("pipeline mode", p, P, true);
    }
    return 0;
}
