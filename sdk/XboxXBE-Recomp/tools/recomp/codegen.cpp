#include "codegen.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <cstdarg>

namespace fs = std::filesystem;

static std::string Fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
static std::string Fmt(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

std::string CodeGen::Hex(uint32_t v) const { return Fmt("0x%Xu", v); }
std::string CodeGen::FuncName(uint32_t va) const { return Fmt("sub_%08X", va); }

std::string CodeGen::CType(unsigned bits, bool s) const {
    switch (bits) {
        case 8: return s ? "int8_t" : "uint8_t";
        case 16: return s ? "int16_t" : "uint16_t";
        case 64: return s ? "int64_t" : "uint64_t";
        default: return s ? "int32_t" : "uint32_t";
    }
}

static const char* Reg32Name(ZydisRegister r) {
    switch (r) {
        case ZYDIS_REGISTER_EAX: case ZYDIS_REGISTER_AX: case ZYDIS_REGISTER_AL: case ZYDIS_REGISTER_AH: return "ctx.eax";
        case ZYDIS_REGISTER_ECX: case ZYDIS_REGISTER_CX: case ZYDIS_REGISTER_CL: case ZYDIS_REGISTER_CH: return "ctx.ecx";
        case ZYDIS_REGISTER_EDX: case ZYDIS_REGISTER_DX: case ZYDIS_REGISTER_DL: case ZYDIS_REGISTER_DH: return "ctx.edx";
        case ZYDIS_REGISTER_EBX: case ZYDIS_REGISTER_BX: case ZYDIS_REGISTER_BL: case ZYDIS_REGISTER_BH: return "ctx.ebx";
        case ZYDIS_REGISTER_ESP: case ZYDIS_REGISTER_SP: return "ctx.esp";
        case ZYDIS_REGISTER_EBP: case ZYDIS_REGISTER_BP: return "ctx.ebp";
        case ZYDIS_REGISTER_ESI: case ZYDIS_REGISTER_SI: return "ctx.esi";
        case ZYDIS_REGISTER_EDI: case ZYDIS_REGISTER_DI: return "ctx.edi";
        default: return nullptr;
    }
}

static bool IsHigh8(ZydisRegister r) {
    return r == ZYDIS_REGISTER_AH || r == ZYDIS_REGISTER_CH || r == ZYDIS_REGISTER_DH || r == ZYDIS_REGISTER_BH;
}

static int RegClassIndex(ZydisRegister r, ZydisRegister first) { return int(r - first); }

std::string CodeGen::RegRead(ZydisRegister r) const {
    if (const char* n = Reg32Name(r)) {
        unsigned w = ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LEGACY_32, r);
        if (w == 32) return n;
        if (w == 16) return Fmt("((uint16_t)%s)", n);
        if (IsHigh8(r)) return Fmt("((uint8_t)(%s >> 8))", n);
        return Fmt("((uint8_t)%s)", n);
    }
    if (r >= ZYDIS_REGISTER_ST0 && r <= ZYDIS_REGISTER_ST7) return Fmt("X87_ST(%d)", RegClassIndex(r, ZYDIS_REGISTER_ST0));
    if (r >= ZYDIS_REGISTER_MM0 && r <= ZYDIS_REGISTER_MM7) return Fmt("ctx.mm[%d]", RegClassIndex(r, ZYDIS_REGISTER_MM0));
    if (r >= ZYDIS_REGISTER_XMM0 && r <= ZYDIS_REGISTER_XMM7) return Fmt("ctx.xmm[%d]", RegClassIndex(r, ZYDIS_REGISTER_XMM0));
    return "0u";
}

std::string CodeGen::RegWrite(ZydisRegister r, const std::string& v) const {
    if (const char* n = Reg32Name(r)) {
        unsigned w = ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LEGACY_32, r);
        if (w == 32) return Fmt("%s = (uint32_t)(%s);", n, v.c_str());
        if (w == 16) return Fmt("%s = (%s & 0xFFFF0000u) | (uint16_t)(%s);", n, n, v.c_str());
        if (IsHigh8(r)) return Fmt("%s = (%s & 0xFFFF00FFu) | ((uint32_t)(uint8_t)(%s) << 8);", n, n, v.c_str());
        return Fmt("%s = (%s & 0xFFFFFF00u) | (uint8_t)(%s);", n, n, v.c_str());
    }
    if (r >= ZYDIS_REGISTER_ST0 && r <= ZYDIS_REGISTER_ST7)
        return Fmt("X87_ST(%d) = %s;", RegClassIndex(r, ZYDIS_REGISTER_ST0), v.c_str());
    if (r >= ZYDIS_REGISTER_MM0 && r <= ZYDIS_REGISTER_MM7)
        return Fmt("ctx.mm[%d] = %s;", RegClassIndex(r, ZYDIS_REGISTER_MM0), v.c_str());
    return Fmt("/* write to segment or unknown register */ (void)(%s);", v.c_str());
}

std::string CodeGen::AddrExpr(const ZydisDecodedOperand& o, bool seg) const {
    // MPayne-nx (2026-11-27): a memory operand that is one register plus a small displacement (no index, no fs) is a
    // 64-bit offset from base, so the displacement can go into the host load's own offset and one host register can
    // serve every field read through the same guest pointer; the generated code's X86_GMEM* take it as it is. It
    // differs from the 32-bit sum only where that sum would wrap past 0 or 4 GB, which an address the game can use
    // never does (a valid pointer with an offset under 64 KB). lea (seg false) stays 32-bit arithmetic.
    if (seg && addr64_enabled_ && o.mem.base != ZYDIS_REGISTER_NONE && o.mem.index == ZYDIS_REGISTER_NONE &&
        o.mem.segment != ZYDIS_REGISTER_FS && ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LEGACY_32, o.mem.base) == 32) {
        const char* n = Reg32Name(o.mem.base);
        int64_t d = o.mem.disp.has_displacement ? int64_t(int32_t(uint32_t(o.mem.disp.value))) : 0;
        if (n && d >= -0x10000 && d <= 0x10000) {
            if (d == 0) return Fmt("((uint64_t)%s)", n);
            if (d > 0) return Fmt("((uint64_t)%s + 0x%Xu)", n, uint32_t(d));
            return Fmt("((uint64_t)%s - 0x%Xu)", n, uint32_t(-d));
        }
    }
    std::string e;
    if (o.mem.base != ZYDIS_REGISTER_NONE) {
        const char* n = Reg32Name(o.mem.base);
        e = n ? n : "0u";
    }
    if (o.mem.index != ZYDIS_REGISTER_NONE) {
        const char* n = Reg32Name(o.mem.index);
        if (!e.empty()) e += " + ";
        e += n ? n : "0u";
        if (o.mem.scale > 1) e += Fmt(" * %uu", o.mem.scale);
    }
    uint32_t disp = uint32_t(o.mem.disp.value);
    if (o.mem.disp.has_displacement && disp) {
        if (!e.empty()) e += " + ";
        e += Hex(disp);
    }
    if (e.empty()) e = "0u";
    if (seg && o.mem.segment == ZYDIS_REGISTER_FS) e = "ctx.fs_base + " + e;
    return "(uint32_t)(" + e + ")";
}

std::string CodeGen::Mem(unsigned bits, const std::string& ea) const {
    switch (bits) {
        case 8: return "X86_GMEM8(" + ea + ")";
        case 16: return "X86_GMEM16(" + ea + ")";
        case 64: return "X86_GMEM64(" + ea + ")";
        default: return "X86_GMEM32(" + ea + ")";
    }
}

std::string CodeGen::Read(const ZydisDecodedOperand& o, const std::string& ea) const {
    switch (o.type) {
        case ZYDIS_OPERAND_TYPE_REGISTER: return RegRead(o.reg.value);
        case ZYDIS_OPERAND_TYPE_MEMORY: return Mem(o.size, ea);
        case ZYDIS_OPERAND_TYPE_IMMEDIATE: {
            uint64_t v = o.imm.value.u;
            return Hex(uint32_t(v));
        }
        default: return "0u";
    }
}

std::string CodeGen::Write(const ZydisDecodedOperand& o, const std::string& ea, const std::string& v) const {
    if (o.type == ZYDIS_OPERAND_TYPE_REGISTER) return RegWrite(o.reg.value, v);
    if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) return Mem(o.size, ea) + " = (" + CType(o.size) + ")(" + v + ");";
    return "/* bad write */";
}

std::string CodeGen::Text(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops) const {
    static ZydisFormatter fmt = [] {
        ZydisFormatter f;
        ZydisFormatterInit(&f, ZYDIS_FORMATTER_STYLE_INTEL);
        return f;
    }();
    char buf[256];
    ZydisFormatterFormatInstruction(&fmt, &in, ops, in.operand_count_visible, buf, sizeof(buf), va, nullptr);
    for (char* p = buf; *p; p++)
        if (*p == '*' && p[1] == '/') *p = 'x';
    return buf;
}

void CodeGen::Unimpl(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops) {
    std::string t = Text(va, in, ops);
    unimpl_[ZydisMnemonicGetString(in.mnemonic)]++;
    std::string esc;
    for (char c : t) esc += c == '"' ? '\'' : c;
    Line(Fmt("\tx86_trap(ctx, 0x%X, \"unimplemented: %s\");", va, esc.c_str()));
}

std::string CodeGen::Target(uint32_t t) {
    if (body_set_.count(t) && t != entry_) {
        labels_.insert(t);
        return Fmt("goto loc_%08X;", t);
    }
    if (t == entry_) {
        labels_.insert(t);
        return Fmt("goto loc_%08X;", t);
    }
    // (2026-11-30) [xbe] reg_icalls: a tail transfer between two register entries passes the four in host registers
    // (X86_SAVE_FLAGS_R: the flags and the callee-saved locals to the context, as before any transfer; CsrApply)
    if (an_.functions.count(t) && an_.cfg.reg_icalls && RegCall(entry_) && RegCall(t)) {
        reg_tails_++;
        return Fmt("{ X86_SAVE_FLAGS_R(); X86_RTAIL(%s); }", FuncName(t).c_str());
    }
    if (an_.functions.count(t)) return Fmt("{ X86_SAVE_FLAGS(); %s(ctx, base); return; }", FuncName(t).c_str());
    return Fmt("{ X86_SAVE_FLAGS(); X86_ICALL(0x%Xu); return; }", t);
}

std::string CodeGen::Cond(ZydisMnemonic m) {
    if (pending_.valid) {
        unsigned w = pending_.bits;
        std::string U = "(" + CType(w) + ")", S = "(" + CType(w, true) + ")";
        std::string a = U + "ca", b = U + "cb", sa = S + "ca", sb = S + "cb";
        if (pending_.is_test) {
            std::string r = "(" + U + "(ca & cb))", sr = "(" + S + "(ca & cb))";
            switch (m) {
                case ZYDIS_MNEMONIC_JZ: case ZYDIS_MNEMONIC_SETZ: case ZYDIS_MNEMONIC_CMOVZ: return r + " == 0";
                case ZYDIS_MNEMONIC_JNZ: case ZYDIS_MNEMONIC_SETNZ: case ZYDIS_MNEMONIC_CMOVNZ: return r + " != 0";
                case ZYDIS_MNEMONIC_JS: case ZYDIS_MNEMONIC_SETS: case ZYDIS_MNEMONIC_CMOVS:
                case ZYDIS_MNEMONIC_JL: case ZYDIS_MNEMONIC_SETL: case ZYDIS_MNEMONIC_CMOVL: return sr + " < 0";
                case ZYDIS_MNEMONIC_JNS: case ZYDIS_MNEMONIC_SETNS: case ZYDIS_MNEMONIC_CMOVNS:
                case ZYDIS_MNEMONIC_JNL: case ZYDIS_MNEMONIC_SETNL: case ZYDIS_MNEMONIC_CMOVNL: return sr + " >= 0";
                case ZYDIS_MNEMONIC_JLE: case ZYDIS_MNEMONIC_SETLE: case ZYDIS_MNEMONIC_CMOVLE: return sr + " <= 0";
                case ZYDIS_MNEMONIC_JNLE: case ZYDIS_MNEMONIC_SETNLE: case ZYDIS_MNEMONIC_CMOVNLE: return sr + " > 0";
                case ZYDIS_MNEMONIC_JBE: case ZYDIS_MNEMONIC_SETBE: case ZYDIS_MNEMONIC_CMOVBE: return r + " == 0";
                case ZYDIS_MNEMONIC_JNBE: case ZYDIS_MNEMONIC_SETNBE: case ZYDIS_MNEMONIC_CMOVNBE: return r + " != 0";
                default: break;
            }
        } else {
            switch (m) {
                case ZYDIS_MNEMONIC_JZ: case ZYDIS_MNEMONIC_SETZ: case ZYDIS_MNEMONIC_CMOVZ: return a + " == " + b;
                case ZYDIS_MNEMONIC_JNZ: case ZYDIS_MNEMONIC_SETNZ: case ZYDIS_MNEMONIC_CMOVNZ: return a + " != " + b;
                case ZYDIS_MNEMONIC_JB: case ZYDIS_MNEMONIC_SETB: case ZYDIS_MNEMONIC_CMOVB: return a + " < " + b;
                case ZYDIS_MNEMONIC_JNB: case ZYDIS_MNEMONIC_SETNB: case ZYDIS_MNEMONIC_CMOVNB: return a + " >= " + b;
                case ZYDIS_MNEMONIC_JBE: case ZYDIS_MNEMONIC_SETBE: case ZYDIS_MNEMONIC_CMOVBE: return a + " <= " + b;
                case ZYDIS_MNEMONIC_JNBE: case ZYDIS_MNEMONIC_SETNBE: case ZYDIS_MNEMONIC_CMOVNBE: return a + " > " + b;
                case ZYDIS_MNEMONIC_JL: case ZYDIS_MNEMONIC_SETL: case ZYDIS_MNEMONIC_CMOVL: return sa + " < " + sb;
                case ZYDIS_MNEMONIC_JNL: case ZYDIS_MNEMONIC_SETNL: case ZYDIS_MNEMONIC_CMOVNL: return sa + " >= " + sb;
                case ZYDIS_MNEMONIC_JLE: case ZYDIS_MNEMONIC_SETLE: case ZYDIS_MNEMONIC_CMOVLE: return sa + " <= " + sb;
                case ZYDIS_MNEMONIC_JNLE: case ZYDIS_MNEMONIC_SETNLE: case ZYDIS_MNEMONIC_CMOVNLE: return sa + " > " + sb;
                case ZYDIS_MNEMONIC_JS: case ZYDIS_MNEMONIC_SETS: case ZYDIS_MNEMONIC_CMOVS: return "(" + S + "(" + a + " - " + b + ")) < 0";
                case ZYDIS_MNEMONIC_JNS: case ZYDIS_MNEMONIC_SETNS: case ZYDIS_MNEMONIC_CMOVNS: return "(" + S + "(" + a + " - " + b + ")) >= 0";
                default: break;
            }
        }
    }
    switch (m) {
        case ZYDIS_MNEMONIC_JO: case ZYDIS_MNEMONIC_SETO: case ZYDIS_MNEMONIC_CMOVO: return "of";
        case ZYDIS_MNEMONIC_JNO: case ZYDIS_MNEMONIC_SETNO: case ZYDIS_MNEMONIC_CMOVNO: return "!of";
        case ZYDIS_MNEMONIC_JB: case ZYDIS_MNEMONIC_SETB: case ZYDIS_MNEMONIC_CMOVB: case ZYDIS_MNEMONIC_FCMOVB: return "cf";
        case ZYDIS_MNEMONIC_JNB: case ZYDIS_MNEMONIC_SETNB: case ZYDIS_MNEMONIC_CMOVNB: case ZYDIS_MNEMONIC_FCMOVNB: return "!cf";
        case ZYDIS_MNEMONIC_JZ: case ZYDIS_MNEMONIC_SETZ: case ZYDIS_MNEMONIC_CMOVZ: case ZYDIS_MNEMONIC_FCMOVE: return "zf";
        case ZYDIS_MNEMONIC_JNZ: case ZYDIS_MNEMONIC_SETNZ: case ZYDIS_MNEMONIC_CMOVNZ: case ZYDIS_MNEMONIC_FCMOVNE: return "!zf";
        case ZYDIS_MNEMONIC_JBE: case ZYDIS_MNEMONIC_SETBE: case ZYDIS_MNEMONIC_CMOVBE: case ZYDIS_MNEMONIC_FCMOVBE: return "(cf | zf)";
        case ZYDIS_MNEMONIC_JNBE: case ZYDIS_MNEMONIC_SETNBE: case ZYDIS_MNEMONIC_CMOVNBE: case ZYDIS_MNEMONIC_FCMOVNBE: return "!(cf | zf)";
        case ZYDIS_MNEMONIC_JS: case ZYDIS_MNEMONIC_SETS: case ZYDIS_MNEMONIC_CMOVS: return "sf";
        case ZYDIS_MNEMONIC_JNS: case ZYDIS_MNEMONIC_SETNS: case ZYDIS_MNEMONIC_CMOVNS: return "!sf";
        case ZYDIS_MNEMONIC_JP: case ZYDIS_MNEMONIC_SETP: case ZYDIS_MNEMONIC_CMOVP: case ZYDIS_MNEMONIC_FCMOVU: return "pf";
        case ZYDIS_MNEMONIC_JNP: case ZYDIS_MNEMONIC_SETNP: case ZYDIS_MNEMONIC_CMOVNP: case ZYDIS_MNEMONIC_FCMOVNU: return "!pf";
        case ZYDIS_MNEMONIC_JL: case ZYDIS_MNEMONIC_SETL: case ZYDIS_MNEMONIC_CMOVL: return "(sf != of)";
        case ZYDIS_MNEMONIC_JNL: case ZYDIS_MNEMONIC_SETNL: case ZYDIS_MNEMONIC_CMOVNL: return "(sf == of)";
        case ZYDIS_MNEMONIC_JLE: case ZYDIS_MNEMONIC_SETLE: case ZYDIS_MNEMONIC_CMOVLE: return "(zf | (sf != of))";
        case ZYDIS_MNEMONIC_JNLE: case ZYDIS_MNEMONIC_SETNLE: case ZYDIS_MNEMONIC_CMOVNLE: return "(!zf && sf == of)";
        case ZYDIS_MNEMONIC_JCXZ: return "(uint16_t)ctx.ecx == 0";
        case ZYDIS_MNEMONIC_JECXZ: return "ctx.ecx == 0";
        default: return "false /* unknown condition */";
    }
}

// MPayne-nx: the jump's condition from the compare's two values (codegen.h). ah holds C0 (0x01), C2 (0x04) and C3
// (0x40) as the compare left them: 0 for greater, C0 for less, C3 for equal, all three for unordered (x87_compare);
// test ah, imm with imm within those bits gives r = ah & imm, and the jump's outcome for each of the four results
// is fixed. The condition names the results that jump.
std::string CodeGen::FusedCond(ZydisMnemonic m) const {
    if (m != ZYDIS_MNEMONIC_JZ && m != ZYDIS_MNEMONIC_JNZ && m != ZYDIS_MNEMONIC_JP && m != ZYDIS_MNEMONIC_JNP) return "";
    static const unsigned ah[4] = {0x00, 0x01, 0x40, 0x45};  // greater, less, equal, unordered
    unsigned set = 0;
    for (int o = 0; o < 4; o++) {
        unsigned r = ah[o] & fuse_imm_, bits = 0;
        for (unsigned x = r; x; x &= x - 1) bits++;
        bool even = (bits & 1) == 0;  // pf = 1
        bool jump = m == ZYDIS_MNEMONIC_JZ ? r == 0 : m == ZYDIS_MNEMONIC_JNZ ? r != 0 : m == ZYDIS_MNEMONIC_JP ? even : !even;
        if (jump) set |= 1u << o;
    }
    const unsigned GT = 1, LT = 2, EQ = 4, UN = 8;
    // MPayne-nx (2026-11-27): the quiet comparisons (the same truth for every pair, NaNs included; only the host's
    // floating-point exception flags differ, which nothing reads). C's < > <= >= are signalling: on AArch64 GCC
    // emitted an fcmpe for the branch beside x87_compare's quiet fcmp of the same two values; quiet, they can share it
    switch (set) {
        case 0: return "false";
        case GT | LT | EQ | UN: return "true";
        case GT: return "__builtin_isgreater(x87ca, x87cb)";
        case LT: return "__builtin_isless(x87ca, x87cb)";
        case EQ: return "x87ca == x87cb";
        case UN: return "__builtin_isunordered(x87ca, x87cb)";
        case LT | EQ | UN: return "!__builtin_isgreater(x87ca, x87cb)";
        case GT | EQ | UN: return "!__builtin_isless(x87ca, x87cb)";
        case GT | LT | UN: return "!(x87ca == x87cb)";
        case GT | LT | EQ: return "!__builtin_isunordered(x87ca, x87cb)";
        case LT | EQ: return "__builtin_islessequal(x87ca, x87cb)";
        case GT | EQ: return "__builtin_isgreaterequal(x87ca, x87cb)";
        case GT | LT: return "__builtin_islessgreater(x87ca, x87cb)";
        case EQ | UN: return "!__builtin_islessgreater(x87ca, x87cb)";
        case GT | UN: return "!__builtin_islessequal(x87ca, x87cb)";
        case LT | UN: return "!__builtin_isgreaterequal(x87ca, x87cb)";
    }
    return "";
}

void CodeGen::EmitInsn(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops, uint32_t next_body) {
    insn_count_++;
    bool keep_pending = false;
    auto m = in.mnemonic;
    uint32_t next = va + in.length;
    // MPayne-nx: the compare / fnstsw ax / test ah / jump chain (codegen.h); each instruction ends it unless it
    // moves it on below
    const int fuse_prev = fuse_stage_;
    fuse_stage_ = 0;
    fuse_next_ = false;
    if (m == ZYDIS_MNEMONIC_FWAIT ||
        (m == ZYDIS_MNEMONIC_FSTP && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER && ops[0].reg.value == ZYDIS_REGISTER_ST0))
        fuse_stage_ = fuse_prev;  // neither touches ax nor C0 C2 C3
    else if (m == ZYDIS_MNEMONIC_FNSTSW && fuse_prev == 1 && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
             ops[0].reg.value == ZYDIS_REGISTER_AX)
        fuse_stage_ = 2;
    else if (m == ZYDIS_MNEMONIC_TEST && fuse_prev == 2 && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
             ops[0].reg.value == ZYDIS_REGISTER_AH && ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
             (uint32_t(ops[1].imm.value.u) & 0xFFu & ~0x45u) == 0) {
        fuse_stage_ = 3;
        fuse_imm_ = uint32_t(ops[1].imm.value.u) & 0xFFu;
    }

    // control flow first
    switch (m) {
        case ZYDIS_MNEMONIC_CALL: {
            if (ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                uint32_t t = uint32_t(next + ops[0].imm.value.s);
                if (t == next) {  // call $+5 only pushes eip
                    Line(Fmt("\tX86_PUSH32(0x%Xu);", next));
                } else if (an_.functions.count(t) && RegCall(t)) {
                    // (2026-11-30) [xbe] reg_calls: the callee's register entry; /*RCL<*/ /*RCL>site*/ are the call's
                    // two ends for CsrApply (the csr check's markers only: nothing goes through the context).
                    // [xbe] ret_skip: esp moved past the return address's slot without writing it (X86_LSKIP32) when
                    // the callee never reaches that slot (ret_free_)
                    const bool skip = ret_free_.count(t) != 0;
                    Line(Fmt("\t/*RCL<*/%s(0x%Xu); X86_RCALL(%s);/*RCL>%08X*/", skip ? "X86_LSKIP32" : "X86_PUSH32", next,
                             FuncName(t).c_str(), next));
                    reg_sites_++;
                    if (skip) ret_skip_sites_++;
                } else if (an_.functions.count(t)) {
                    // /*LCS<*/ /*LCS>site*/: a call's two ends, for [xbe] csr_locals (codegen_emit.cpp, CsrApply);
                    // /*ESP+n*/ after them (series a19, [xbe] esp_known): the callee's rets pop n bytes past the
                    // return address and its stack is regular (EspRet), so the caller computes its esp after the call
                    std::string esp;
                    if (auto er = esp_ret_.find(t); an_.cfg.esp_known && er != esp_ret_.end()) {
                        esp = Fmt("/*ESP+%d*/", er->second);
                        esp_sites_++;
                    }
                    Line(Fmt("\t/*LCS<*/X86_PUSH32(0x%Xu); %s(ctx, base);/*LCS>%08X*/%s", next, FuncName(t).c_str(), next,
                             esp.c_str()));
                } else {
                    Line(Fmt("\t/*LCS<*/X86_PUSH32(0x%Xu); X86_ICALL(0x%Xu);/*LCS>%08X*/", next, t, next));
                }
            } else if (ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY && ops[0].mem.base == ZYDIS_REGISTER_NONE &&
                       ops[0].mem.index == ZYDIS_REGISTER_NONE && ops[0].mem.segment != ZYDIS_REGISTER_FS &&
                       uint32_t(ops[0].mem.disp.value) >= an_.img.kernel_thunk &&
                       uint32_t(ops[0].mem.disp.value) < an_.img.kernel_thunk + 0x400) {
                uint32_t slot = uint32_t(ops[0].mem.disp.value), ord = 0;
                an_.img.Read32(slot, ord);
                Line(Fmt("\t/*LCS<*/X86_PUSH32(0x%Xu); x86_kernel(ctx, base, %u);/*LCS>%08X*/", next, ord & 0x7FFFFFFF, next));
            } else {
                std::string ea = ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY ? AddrExpr(ops[0]) : "";
                // [icall]: the site's usual target called directly when the pointer holds it (the same function the
                // dispatch would find: a recompiled function, never a catch continuation)
                auto pr = an_.cfg.icall_predict.find(next);
                std::string tests;
                if (pr != an_.cfg.icall_predict.end())
                    for (uint32_t target : pr->second)
                        if (an_.functions.count(target) && !an_.continuations.count(target))
                            // no __builtin_expect: with it GCC put the X86_ICALL path in a cold section far away, and
                            // every site the pointer missed (all of them in an A/B's B half) cost a miss (series a5)
                            tests += Fmt("if (t == 0x%Xu && x86_ipred_on) { ctx.last_icall = t; %s(ctx, base); } else ",
                                         target, FuncName(target).c_str());
                // (2026-11-30) [xbe] reg_icalls: the usual targets through their register entries, the rest through
                // x86_icall_reg, when every usual target of the site has one
                std::string rtests;
                bool all_reg = an_.cfg.reg_calls && an_.cfg.vol_locals && an_.cfg.reg_icalls && !tests.empty();
                if (all_reg && pr != an_.cfg.icall_predict.end())
                    for (uint32_t target : pr->second)
                        if (an_.functions.count(target) && !an_.continuations.count(target)) {
                            if (!RegCall(target)) all_reg = false;
                            rtests += Fmt("if (t == 0x%Xu && x86_ipred_on) { ctx.last_icall = t; X86_RCALL(%s); } else ",
                                          target, FuncName(target).c_str());
                        }
                if (all_reg) {
                    Line(Fmt("\t{ uint32_t t = %s; /*RCL<*/X86_PUSH32(0x%Xu); %sX86_RICALL(t);/*RCL>%08X*/ }",
                             Read(ops[0], ea).c_str(), next, rtests.c_str(), next));
                    reg_isites_++;
                } else if (!tests.empty()) {
                    Line(Fmt("\t{ uint32_t t = %s; /*LCS<*/X86_PUSH32(0x%Xu); %s{ X86_ICALL(t); }/*LCS>%08X*/ }",
                             Read(ops[0], ea).c_str(), next, tests.c_str(), next));
                } else if (an_.cfg.reg_calls && an_.cfg.vol_locals && an_.cfg.reg_icalls) {
                    // (2026-11-30) [xbe] reg_icalls: through the target's register entry when it has one (x86_icall_reg)
                    Line(Fmt("\t{ uint32_t t = %s; /*RCL<*/X86_PUSH32(0x%Xu); X86_RICALL(t);/*RCL>%08X*/ }",
                             Read(ops[0], ea).c_str(), next, next));
                    reg_isites_++;
                } else {
                    Line(Fmt("\t{ uint32_t t = %s; /*LCS<*/X86_PUSH32(0x%Xu); X86_ICALL(t);/*LCS>%08X*/ }",
                             Read(ops[0], ea).c_str(), next, next));
                }
            }
            pending_.valid = false;
            return;
        }
        case ZYDIS_MNEMONIC_JMP: {
            if (ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                uint32_t t = uint32_t(next + ops[0].imm.value.s);
                // backward jumps get a compiler barrier so spin loops reread memory other threads write
                if (t <= va) Line("\tX86_BARRIER();");
                Line("\t" + Target(t));
            } else {
                auto jt = an_.jump_tables.find(va);
                std::string ea = ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY ? AddrExpr(ops[0]) : "";
                if (jt != an_.jump_tables.end()) {
                    Line(Fmt("\tswitch (%s) {", Read(ops[0], ea).c_str()));
                    std::set<uint32_t> done;
                    for (uint32_t t : jt->second.targets) {
                        if (!done.insert(t).second) continue;
                        Line(Fmt("\tcase 0x%Xu: %s", t, Target(t).c_str()));
                    }
                    Line(Fmt("\tdefault: { X86_SAVE_FLAGS(); X86_ICALL(%s); return; }", Read(ops[0], ea).c_str()));
                    Line("\t}");
                } else if (ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY && ops[0].mem.base == ZYDIS_REGISTER_NONE &&
                           ops[0].mem.index == ZYDIS_REGISTER_NONE &&
                           uint32_t(ops[0].mem.disp.value) >= an_.img.kernel_thunk &&
                           uint32_t(ops[0].mem.disp.value) < an_.img.kernel_thunk + 0x400) {
                    uint32_t ord = 0;
                    an_.img.Read32(uint32_t(ops[0].mem.disp.value), ord);
                    Line(Fmt("\tx86_kernel(ctx, base, %u); return;", ord & 0x7FFFFFFF));
                } else {
                    Line(Fmt("\t{ uint32_t t = %s; X86_SAVE_FLAGS(); X86_ICALL(t); return; }", Read(ops[0], ea).c_str()));
                }
            }
            pending_.valid = false;
            return;
        }
        case ZYDIS_MNEMONIC_RET: {
            uint32_t n = in.operand_count_visible && ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE ? uint32_t(ops[0].imm.value.u) : 0;
            // /*RET*/: where [xbe] vol_locals writes its locals back (codegen_emit.cpp, CsrApply)
            Line(Fmt("\tctx.esp += %u; /*RET*/return;", 4 + n));
            pending_.valid = false;
            return;
        }
        case ZYDIS_MNEMONIC_LOOP:
        case ZYDIS_MNEMONIC_LOOPE:
        case ZYDIS_MNEMONIC_LOOPNE: {
            uint32_t t = uint32_t(next + ops[0].imm.value.s);
            const char* extra = m == ZYDIS_MNEMONIC_LOOPE ? " && zf" : m == ZYDIS_MNEMONIC_LOOPNE ? " && !zf" : "";
            Line(Fmt("\tif (--ctx.ecx != 0%s) { X86_BARRIER(); %s }", extra, Target(t).c_str()));
            pending_.valid = false;
            return;
        }
        default:
            break;
    }
    if (in.meta.category == ZYDIS_CATEGORY_COND_BR) {
        uint32_t t = uint32_t(next + ops[0].imm.value.s);
        std::string c = fuse_prev == 3 ? FusedCond(m) : "";
        if (!c.empty()) {
            fuse_count_++;
            // RECOMP_X87_FUSE_CHECK=1 (a test build): the flags' condition as well, and a trap where they differ
            if (fuse_check_)
                Line(Fmt("\tif ((%s) != (%s)) x86_trap(ctx, 0x%X, \"fused x87 jump differs\");", c.c_str(), Cond(m).c_str(), va));
        } else {
            c = Cond(m);
        }
        Line(Fmt("\tif (%s) { %s%s }", c.c_str(), t <= va ? "X86_BARRIER(); " : "", Target(t).c_str()));
        pending_.valid = false;
        return;
    }

    bool ok = EmitInteger(va, in, ops) || EmitString(va, in, ops) || EmitX87(va, in, ops) || EmitSse(va, in, ops) ||
              EmitMmx(va, in, ops);
    if (!ok) Unimpl(va, in, ops);
    if (fuse_next_) fuse_stage_ = 1;  // a compare that kept its values
    if (m == ZYDIS_MNEMONIC_CMP || m == ZYDIS_MNEMONIC_TEST) keep_pending = true;
    else if (in.cpu_flags && !(in.cpu_flags->modified | in.cpu_flags->set_0 | in.cpu_flags->set_1 | in.cpu_flags->undefined))
        keep_pending = pending_.valid;
    if (!keep_pending) pending_.valid = false;
}
