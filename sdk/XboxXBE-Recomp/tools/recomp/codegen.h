#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <unordered_set>

#include "analysis.h"

class CodeGen {
public:
    CodeGen(const Analysis& an, std::filesystem::path out) : an_(an), out_(std::move(out)) {}
    bool Run();

private:
    struct Op {
        const ZydisDecodedOperand* o = nullptr;
        std::string ea;  // name of the address temp when memory
    };

    std::string EmitFunction(uint32_t entry);
    bool CheckHooks(const std::vector<uint32_t>& funcs) const;
    int RetBytes(const std::vector<uint32_t>& body) const;  // the one ret n of a body, or -1
    void EmitHooks(uint32_t va, bool after);
    void EmitInsn(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops, uint32_t next_body);

    // operand helpers
    std::string RegRead(ZydisRegister r) const;
    std::string RegWrite(ZydisRegister r, const std::string& v) const;
    std::string AddrExpr(const ZydisDecodedOperand& o, bool with_segment = true) const;
    std::string Read(const ZydisDecodedOperand& o, const std::string& ea) const;
    std::string Write(const ZydisDecodedOperand& o, const std::string& ea, const std::string& v) const;
    std::string Mem(unsigned bits, const std::string& ea) const;
    std::string CType(unsigned bits, bool is_signed = false) const;

    std::string Cond(ZydisMnemonic m);
    std::string Target(uint32_t t);  // goto or tail call
    std::string Hex(uint32_t v) const;
    std::string FuncName(uint32_t va) const;
    // [xbe] reg_calls: whether the function at va has the register entry (codegen_emit.cpp)
    bool RegCall(uint32_t va) const;
    size_t reg_sites_ = 0, reg_count_ = 0, reg_isites_ = 0, reg_tails_ = 0;
    void Line(const std::string& s) { body_ += s; body_ += '\n'; }
    void Unimpl(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);
    std::string Text(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops) const;

    // instruction groups
    bool EmitInteger(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);
    bool EmitString(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);
    bool EmitX87(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);
    bool EmitSse(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);
    bool EmitMmx(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);

    const Analysis& an_;
    std::filesystem::path out_;
    std::string body_;
    uint32_t entry_ = 0;
    std::set<uint32_t> body_set_;
    std::set<uint32_t> labels_;
    // cmp/test peephole
    struct Pending {
        bool valid = false;
        bool is_test = false;
        unsigned bits = 32;
    } pending_;
    std::map<std::string, size_t> unimpl_;
    size_t insn_count_ = 0;
    int ret_bytes_ = -1;

    // MP2-nx: the x87 stack cached in locals within a block (codegen_fp.cpp). From a block's first x87 instruction,
    // x87t holds ctx.top and the eight slots x87t + 0..7 live in x87r0..7, loaded on first read; the depth since then
    // is tracked here, so every st(i) is a fixed local. Labels, jumps, calls, returns, hooks and the x87 instructions
    // that read the stack another way write the dirty slots and ctx.top back first (XcFlush). Each operation computes
    // exactly what it did through ctx.st; only where the values wait between operations changes.
    bool xc_enabled_ = true;  // RECOMP_X87_CACHE=0 in the environment turns it off
    bool xc_on_ = false;
    int xc_rel_ = 0;  // ctx.top = x87t + xc_rel_ (mod 8)
    unsigned xc_loaded_ = 0, xc_dirty_ = 0;
    bool xc_used_ = false;  // this function uses the locals
    void XcFlush();
    std::string XcBegin();
    std::string XcGet(int i, std::string& pre);
    std::string XcSet(int i);
    std::string XcPush(const std::string& value);
    void XcPop() { xc_rel_ = (xc_rel_ + 1) & 7; }
    bool EmitX87Cached(uint32_t va, const ZydisDecodedInstruction& in, const ZydisDecodedOperand* ops);

    // MPayne-nx (2026-11-27): an x87 compare read back through fnstsw ax and test ah, imm by a jump. The compare,
    // the status word, ax and the flags are written exactly as before; the jump alone tests the compare's two values
    // (x87ca, x87cb) instead of the bits that went through ah, so it no longer waits on them. Stage 1 after the
    // compare (cached path), 2 after fnstsw ax, 3 after test ah, imm with imm within C0 C2 C3 (0x45); fwait and
    // fstp st0 between them keep the stage, anything else, a label or a hook ends it. RECOMP_X87_FUSE=0 turns it off.
    bool addr64_enabled_ = true;  // MPayne-nx: register + small displacement as a 64-bit offset (AddrExpr); RECOMP_ADDR64=0 off
    bool fuse_enabled_ = true;
    bool fuse_check_ = false;  // RECOMP_X87_FUSE_CHECK=1: each fused jump also tests the flags and traps on a difference
    int fuse_stage_ = 0;
    bool fuse_next_ = false;  // the instruction being emitted was a compare that set x87ca and x87cb
    unsigned fuse_imm_ = 0;
    bool fuse_used_ = false;
    size_t fuse_count_ = 0;
    size_t inline_count_ = 0;  // [xbe] inline functions emitted as X86_FUNC_INLINE
    size_t reg_inline_count_ = 0;  // [xbe] reg_inline bodies emitted as X86_BODY_INL (series a44)
    size_t csr_count_ = 0;     // [xbe] csr_locals: functions emitted with registers in host locals
    size_t hot_count_ = 0;     // [hot] funcs: functions emitted into .text.hot
    // (series a19) [xbe] esp_known: the bytes past the return address each regular function's rets pop (EspRet)
    std::unordered_map<uint32_t, int> esp_ret_;
    size_t esp_sites_ = 0;  // direct call sites that compute esp after the call
    // touches (2026-11-30, [xbe] ret_skip): set when the function may read or write its own return address's slot,
    // or point at it (EspRet's walk also checks each instruction's visible memory operands)
    // heights (2026-11-30, [xbe] save_skip): each reached instruction's heights before it, {d, dk, e, ek}, as the walk
    // last left them
    int EspRet(uint32_t entry, bool* touches = nullptr,
               std::unordered_map<uint32_t, std::array<int32_t, 4>>* heights = nullptr) const;
    // (2026-11-30) [xbe] save_skip: in a function that keeps registers in host locals (mask), the prologue pushes of
    // their entry values whose slots only the matching pops read (pushes, pops: instruction address -> register 0-3)
    void SaveSlots(uint32_t entry, uint8_t mask, std::map<uint32_t, int>& pushes, std::map<uint32_t, int>& pops) const;
    std::map<uint32_t, int> save_push_, save_pop_;  // this function's (EmitFunction)
    size_t save_funcs_ = 0, save_pushes_ = 0, save_pops_ = 0;
    // (2026-11-30) [xbe] ret_skip: the functions a direct call need not write the return address for (RetFree)
    std::unordered_set<uint32_t> ret_free_;
    size_t ret_skip_sites_ = 0;
    std::string FusedCond(ZydisMnemonic m) const;  // empty when the jump is not one it handles
};
