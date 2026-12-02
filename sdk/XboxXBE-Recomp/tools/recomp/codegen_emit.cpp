#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "codegen.h"

namespace fs = std::filesystem;

static std::string F(const char* f, ...) __attribute__((format(printf, 1, 2)));
static std::string F(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

// rewriting identical files would force a full rebuild of the generated code
static void WriteIfChanged(const fs::path& p, const std::string& text) {
    std::ifstream in(p, std::ios::binary);
    if (in) {
        std::string old((std::istreambuf_iterator<char>(in)), {});
        if (old == text) return;
    }
    std::ofstream out(p, std::ios::binary);
    out << text;
}

// MPayne-nx (2026-11-29), [xbe] csr_locals: in a function the convention survey finds eligible (Analysis::CsrSurvey),
// each register in mask (bit 0 ebx, 1 esi, 2 edi, 3 ebp) lives in a host local l_<reg>, loaded once at entry; the
// context's copy keeps the caller's value, which is what the function's epilogue restores anyway. Every reference in
// the body is renamed (pushes, pops, pushad, leave, string instructions included), so the function computes what it
// did. The context gets the locals back wherever control leaves other than by ret: before a tail transfer into another
// entry (every one starts with X86_SAVE_FLAGS) and around the two runtime helpers that use esi / edi through the
// context (x86_rep_movs, x86_rep_stos; also x86_cpuid, which writes ebx, and x86_priv), reloaded after them. The call
// markers become X86_LCS_PRE / X86_LCS_POST (the
// PC test build's check of each callee; nothing on the Switch); in other functions they go
static void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
    for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
}

// wraps each call of a runtime function that starts with `prefix` (up to its ");") in "{ pre call post}"
static void WrapCalls(std::string& body, const char* prefix, const std::string& pre, const std::string& post) {
    for (size_t p = body.find(prefix); p != std::string::npos;) {
        const size_t end = body.find(");", p);
        if (end == std::string::npos) break;
        const std::string call = body.substr(p, end + 2 - p);
        const std::string wrapped = "{ " + pre + call + " " + post + "}";
        body.replace(p, call.size(), wrapped);
        p = body.find(prefix, p + wrapped.size());
    }
}

static std::string CsrApply(std::string body, uint8_t mask, bool vol, bool vol_all, bool reg) {
    static const char* const kReg[4] = {"ebx", "esi", "edi", "ebp"};
    // (series a17) [xbe] vol_all: ebx/esi/edi/ebp too where csr_locals does not keep them, synced the same way
    std::vector<const char*> kVol = {"eax", "ecx", "edx", "esp"};
    if (vol_all)
        for (int k = 0; k < 4; k++)
            if (!((mask >> k) & 1)) kVol.push_back(kReg[k]);
    // /*ESP+n*/ (series a19) after a call's /*LCS>site*/: the bytes its callee's rets pop (EspRet); returns n, or -1
    // when absent, and erases it
    auto esp_marker = [&body](size_t at) {
        if (body.compare(at, 6, "/*ESP+") != 0) return -1;
        const size_t end = body.find("*/", at + 6);
        const int n = std::atoi(body.substr(at + 6, end - at - 6).c_str());
        body.erase(at, end + 2 - at);
        return n;
    };
    // (2026-11-30) [xbe] reg_calls: a direct call through the callee's register entry passes and gets back the four
    // from the caller's locals: its two ends keep only the csr check (X86_LCS_PRE / POST); its push of the return
    // address moves the local esp (X86_LPUSH32, from the replacement of X86_PUSH32 below)
    ReplaceAll(body, "/*RCL<*/", mask ? F("X86_LCS_PRE(%u); ", mask) : std::string());
    for (size_t p = body.find("/*RCL>"); p != std::string::npos; p = body.find("/*RCL>", p)) {
        const std::string site = body.substr(p + 6, 8);
        const std::string post = mask ? F(" X86_LCS_POST(%u, 0x%su);", mask, site.c_str()) : std::string();
        body.replace(p, 16, post);
        p += post.size();
    }
    if (!mask && !vol) {
        ReplaceAll(body, "/*LCS<*/", "");
        for (size_t p = body.find("/*LCS>"); p != std::string::npos; p = body.find("/*LCS>", p)) {
            body.erase(p, 16);  // "/*LCS>" + 8 hex digits + "*/"
            esp_marker(p);
        }
        ReplaceAll(body, "/*RET*/", "");
        ReplaceAll(body, "/*VRL*/", "");
        return body;
    }
    // [xbe] vol_locals (2026-11-29, series a16): eax/ecx/edx/esp in locals in every function. wbv writes them to the
    // context wherever control or the context leaves the function's code (a call, a helper, a hook, a trap, a tail
    // transfer, a ret), rlv reads them back after a call, a helper or a hook. A call's return address is pushed onto
    // the context's esp after the write-back (X86_CPUSH32), every other push moves the local (X86_LPUSH32)
    std::string wbv, rlv;
    if (vol) {
        ReplaceAll(body, "/*LCS<*/X86_PUSH32(", "/*LCS<*/X86_CPUSH32(");
        ReplaceAll(body, "X86_PUSH32(", "X86_LPUSH32(");
        for (const char* r : kVol) {
            ReplaceAll(body, std::string("ctx.") + r, std::string("l_") + r);
            wbv += F("ctx.%s = l_%s; ", r, r);
            rlv += F("l_%s = ctx.%s; ", r, r);
        }
    }
    // wb: the locals to the context; rl: back from it after a helper, and the context's copies to the entry values
    // again (the caller's, which the context must hold whenever the function is not handing control away: series
    // a11's first PC build left WaitForMultipleObjectsEx's frame pointer and handles there after its rep movs, and the
    // callers that rely on the four found them)
    std::string wb, rl;
    for (int k = 0; k < 4; k++) {
        if (!((mask >> k) & 1)) continue;
        ReplaceAll(body, std::string("ctx.") + kReg[k], std::string("l_") + kReg[k]);
        wb += F("ctx.%s = l_%s; ", kReg[k], kReg[k]);
        rl += F("l_%s = ctx.%s; ctx.%s = e_%s; ", kReg[k], kReg[k], kReg[k], kReg[k]);
    }
    // the runtime helpers that read or write registers through the context: the rep string helpers (ecx, esi, edi),
    // cpuid (eax-edx), the privileged instructions' trap (it logs them)
    for (const char* helper : {"x86_rep_movs(ctx, base, ", "x86_rep_stos(ctx, base, ", "x86_cpuid(ctx", "x86_priv(ctx, "})
        WrapCalls(body, helper, wb + wbv, rl + rlv);
    if (vol) {
        WrapCalls(body, "x86_trap(ctx", wbv, "");  // it logs the registers (and does not return)
        ReplaceAll(body, "\tx86_kernel(ctx, base, ", "\t" + wbv + "x86_kernel(ctx, base, ");  // a jump to an import
    }
    ReplaceAll(body, "X86_SAVE_FLAGS();", "X86_SAVE_FLAGS(); " + wb + wbv);
    // [xbe] reg_icalls: a tail transfer to a register entry writes back only the callee-saved locals (the four go as
    // arguments); after the line above, so its insertions are not matched again
    ReplaceAll(body, "X86_SAVE_FLAGS_R();", "X86_SAVE_FLAGS(); " + wb);
    // [xbe] reg_calls: a body's ret gives its locals back (X86_RRET_L); its other returns follow a transfer through the
    // context (a tail call, a jump to an import or through a pointer), after which the context holds the four
    // (X86_RRET_CTX, applied at the end below, once the renames are done)
    if (reg) ReplaceAll(body, "/*RET*/return;", "X86_RRET_L;");
    ReplaceAll(body, "/*RET*/", wbv);
    // after a hook: the registers read back, and (series a32) the callee-saved ones' context copies the caller's again,
    // as after a helper (a plain hook may now sit in a function that keeps them in locals)
    ReplaceAll(body, "/*VRL*/", rl + rlv);
    ReplaceAll(body, "/*LCS<*/", wbv + (mask ? F("X86_LCS_PRE(%u); ", mask) : std::string()));
    // rlv without esp, for the calls whose callee's stack effect is known (/*ESP+n*/): esp computed (X86_ESP_POST)
    std::string rlv_noesp = rlv;
    ReplaceAll(rlv_noesp, "l_esp = ctx.esp; ", "");
    for (size_t p = body.find("/*LCS>"); p != std::string::npos; p = body.find("/*LCS>", p)) {
        const std::string site = body.substr(p + 6, 8);
        const int esp_n = esp_marker(p + 16);
        std::string post = mask ? F(" X86_LCS_POST(%u, 0x%su);", mask, site.c_str()) : std::string();
        if (vol) post += esp_n >= 0 ? F(" %sX86_ESP_POST(%d, 0x%su);", rlv_noesp.c_str(), esp_n, site.c_str()) : " " + rlv;
        body.replace(p, 16, post);
        p += post.size();
    }
    if (reg) ReplaceAll(body, "return;", "X86_RRET_CTX;");
    return body;
}

// [xbe] reg_calls (with vol_locals): every function but the inlined ones (whose callers take the body itself) and the
// traced ones (whose entry logs through the context) has the register entry
bool CodeGen::RegCall(uint32_t va) const {
    if (!an_.cfg.reg_calls || !an_.cfg.vol_locals) return false;
    if (an_.cfg.trace.count(va)) return false;
    return !an_.cfg.inline_funcs.count(va);
}

std::string CodeGen::EmitFunction(uint32_t entry) {
    entry_ = entry;
    pending_.valid = false;
    std::vector<uint32_t> body = an_.Body(entry);
    body_set_.clear();
    body_set_.insert(body.begin(), body.end());
    labels_.clear();
    // branch targets need labels, collect them before emitting so the peephole never spans one
    std::set<uint32_t> targets;
    for (uint32_t va : body) {
        const Insn* in = an_.InsnAt(va);
        if (!in) continue;
        if (in->flow == Flow::Jcc || in->flow == Flow::Jmp) targets.insert(in->target);
        if (in->flow == Flow::JmpIndirect) {
            auto jt = an_.jump_tables.find(va);
            if (jt != an_.jump_tables.end()) targets.insert(jt->second.targets.begin(), jt->second.targets.end());
        }
    }
    for (size_t i = 0; i < body.size(); i++) {
        const Insn* in = an_.InsnAt(body[i]);
        if (!in) continue;
        uint32_t next = body[i] + in->len;
        bool falls = in->flow == Flow::Normal || in->flow == Flow::Call || in->flow == Flow::CallIndirect || in->flow == Flow::Jcc;
        if (falls && (i + 1 >= body.size() || body[i + 1] != next)) targets.insert(next);
    }
    if (!an_.cfg.hooks.empty()) {
        ret_bytes_ = RetBytes(body);
        for (uint32_t va : body)
            for (auto [it, e] = an_.cfg.hooks.equal_range(va); it != e; ++it)
                for (auto* x : {&it->second.on_true, &it->second.on_false})
                    if (x->set && !x->ret) targets.insert(x->to);
    }
    body_.clear();
    // MP2-nx: the block x87 cache (codegen_fp.cpp) starts empty in every function
    xc_on_ = false;
    xc_used_ = false;
    xc_rel_ = 0;
    xc_loaded_ = xc_dirty_ = 0;
    // MPayne-nx: the compare / fnstsw / test / jump chain (codegen.h) starts empty in every function too
    fuse_stage_ = 0;
    fuse_next_ = false;
    fuse_used_ = false;
    if (body.empty()) Line(F("\tx86_trap(ctx, 0x%X, \"function was not decoded\");", entry));
    // (2026-11-30) [xbe] save_skip: the prologue saves this function need not store (SaveSlots), with their restores
    save_push_.clear();
    save_pop_.clear();
    if (an_.cfg.save_skip && an_.cfg.vol_locals) {
        auto cl = an_.csr_locals.find(entry);
        if (cl != an_.csr_locals.end() && cl->second) SaveSlots(entry, cl->second, save_push_, save_pop_);
        if (!save_push_.empty()) {
            save_funcs_++;
            save_pushes_ += save_push_.size();
            save_pops_ += save_pop_.size();
        }
    }
    static const char* const kSaveReg[4] = {"ebx", "esi", "edi", "ebp"};
    for (size_t i = 0; i < body.size(); i++) {
        uint32_t va = body[i];
        if ((targets.count(va) && va != entry) || (va == entry && body.front() != entry)) {
            XcFlush();  // a label is reached from elsewhere with the stack in ctx
            Line(F("loc_%08X:", va));
            pending_.valid = false;
            fuse_stage_ = 0;
        }
        if (!an_.cfg.hooks.empty() && an_.cfg.hooks.count(va)) XcFlush();
        if (!an_.cfg.hooks.empty()) EmitHooks(va, false);
        const Insn* info = an_.InsnAt(va);
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!info || info->flow == Flow::Invalid || !an_.Decode(va, in, ops)) {
            XcFlush();
            Line(F("\tx86_trap(ctx, 0x%X, \"undecodable instruction\");", va));
            pending_.valid = false;
            fuse_stage_ = 0;
            continue;
        }
        // jumps, calls and returns leave the block: the stack goes back to ctx first
        if (info->flow != Flow::Normal) XcFlush();
        Line("\t// " + F("%08X ", va) + Text(va, in, ops));
        uint32_t next_body = i + 1 < body.size() ? body[i + 1] : 0;
        // [xbe] save_skip: a save not stored, a restore that gives the entry value (neither touches the flags)
        if (auto sp = save_push_.find(va); sp != save_push_.end()) {
            Line(F("\tX86_SAVE_SKIP(ctx.%s);", kSaveReg[sp->second]));
            insn_count_++;
        } else if (auto pp = save_pop_.find(va); pp != save_pop_.end()) {
            Line(F("\tX86_RESTORE_SKIP(ctx.%s, e_%s, 0x%Xu);", kSaveReg[pp->second], kSaveReg[pp->second], va));
            insn_count_++;
        } else {
            EmitInsn(va, in, ops, next_body);
        }
        if (!an_.cfg.hooks.empty() && an_.cfg.hooks.count(va)) XcFlush();
        if (!an_.cfg.hooks.empty()) EmitHooks(va, true);
        bool falls = info->flow == Flow::Normal || info->flow == Flow::Call || info->flow == Flow::CallIndirect ||
                     info->flow == Flow::Jcc;
        uint32_t next = va + info->len;
        if (falls && next_body != next) {
            XcFlush();
            if (an_.InsnAt(next) || an_.functions.count(next))
                Line("\t" + Target(next));
            else
                Line(F("\tx86_trap(ctx, 0x%X, \"fell off decoded code\");", next));
        }
    }
    XcFlush();
    // a function that registers an SEH frame (mov fs:[0], ...) may be where a C++ catch resumes: the CRT's jump to
    // the continuation throws X86Resume, caught by the innermost such frame whose stack holds the resume esp
    bool seh = false;
    for (uint32_t va : body) {
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (an_.Decode(va, in, ops) && in.mnemonic == ZYDIS_MNEMONIC_MOV && ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY &&
            ops[0].mem.segment == ZYDIS_REGISTER_FS && ops[0].mem.base == ZYDIS_REGISTER_NONE &&
            ops[0].mem.index == ZYDIS_REGISTER_NONE && ops[0].mem.disp.value == 0)
            seh = true;
    }
    std::string out;
    // [xbe] inline: placed in every caller (always_inline under LTO), unless it calls itself, which GCC cannot inline
    bool inl = an_.cfg.inline_funcs.count(entry) != 0 && !an_.cfg.trace.count(entry);
    if (inl && body_.find(FuncName(entry) + "(ctx, base)") != std::string::npos) {
        std::fprintf(stderr, "inline: %s calls itself, left out of line\n", FuncName(entry).c_str());
        inl = false;
    }
    if (inl) inline_count_++;
    // [hot] funcs (2026-11-29): placed together in .text.hot (the body and its weak entry); not for inlined or traced
    const bool hot = !inl && an_.cfg.hot_funcs.count(entry) != 0 && !an_.cfg.trace.count(entry);
    if (hot) hot_count_++;
    // (2026-11-30) [xbe] reg_calls: the body with the four as arguments and results (x86_ops.h, X86_BODY); the entries
    // after it. Not for inlined or traced functions (RegCall)
    const bool reg = RegCall(entry);
    // [xbe] reg_inline (series a44): the body and its direct-call entry always_inline under LTO (x86_ops.h,
    // X86_BODY_INL); not for one that calls itself (GCC cannot inline that), nor in .text.hot (its copies are in callers)
    bool rinl = reg && an_.cfg.reg_inline.count(entry) != 0 && !an_.cfg.trace.count(entry);
    if (rinl && (body_.find("X86_RCALL(" + FuncName(entry) + ")") != std::string::npos ||
                 body_.find(FuncName(entry) + "(ctx, base)") != std::string::npos)) {
        std::fprintf(stderr, "reg_inline: %s calls itself, left out of line\n", FuncName(entry).c_str());
        rinl = false;
    }
    if (rinl) reg_inline_count_++;
    if (reg) {
        reg_count_++;
        out += F("%s(__body__%s) {\n", rinl ? "X86_BODY_INL" : hot ? "X86_BODY_HOT" : "X86_BODY",
                 FuncName(entry).c_str());
    } else {
        out += F("%s(__imp__%s) {\n", inl ? "X86_FUNC_INLINE" : hot ? "X86_FUNC_HOT" : "X86_GEN_FUNC",
                 FuncName(entry).c_str());
    }
    if (reg) out += "\tX86_REG_POISON();\n";
    if (seh) out += F("\tconst uint32_t x86_frame = %s;\n\ttry {\n", reg ? "a_esp" : "ctx.esp");
    out += "\tX86_LOAD_FLAGS();\n\tuint32_t ca = 0, cb = 0;\n\t(void)ca; (void)cb;\n";
    // [xbe] csr_locals: the registers this function keeps in host locals (CsrApply above), and the entry values the
    // PC test build's check puts back after each call
    // (series a13) an exception frame no longer excludes (Analysis::CsrSurvey says why): the locals are declared in
    // the try block, and the catch of X86Resume only hands the context to the continuation
    uint8_t csr = 0;
    if (auto it = an_.csr_locals.find(entry); it != an_.csr_locals.end()) csr = it->second;
    if (csr) {
        csr_count_++;
        static const char* const kReg[4] = {"ebx", "esi", "edi", "ebp"};
        for (int k = 0; k < 4; k++)
            if ((csr >> k) & 1) out += F("\tuint32_t l_%s = ctx.%s;\n", kReg[k], kReg[k]);
        out += "\tconst uint32_t e_ebx = ctx.ebx, e_esi = ctx.esi, e_edi = ctx.edi, e_ebp = ctx.ebp;\n"
               "\t(void)e_ebx; (void)e_esi; (void)e_edi; (void)e_ebp;\n";
    }
    // [xbe] vol_locals (series a16): eax/ecx/edx/esp in locals in every function (CsrApply says where they sync)
    const bool vol = an_.cfg.vol_locals;
    const bool vol_all = vol && an_.cfg.vol_all;
    if (vol && reg)
        out += "\tuint32_t l_eax = a_eax, l_ecx = a_ecx, l_edx = a_edx, l_esp = a_esp;\n"
               "\t(void)l_eax; (void)l_ecx; (void)l_edx; (void)l_esp;\n";
    else if (vol)
        out += "\tuint32_t l_eax = ctx.eax, l_ecx = ctx.ecx, l_edx = ctx.edx, l_esp = ctx.esp;\n"
               "\t(void)l_eax; (void)l_ecx; (void)l_edx; (void)l_esp;\n";
    if (vol_all) {
        static const char* const kCs[4] = {"ebx", "esi", "edi", "ebp"};
        for (int k = 0; k < 4; k++)
            if (!((csr >> k) & 1)) out += F("\tuint32_t l_%s = ctx.%s; (void)l_%s;\n", kCs[k], kCs[k], kCs[k]);
    }
    body_ = CsrApply(std::move(body_), csr, vol, vol_all, reg);
    if (xc_used_)
        out += "\tdouble x87r0 = 0, x87r1 = 0, x87r2 = 0, x87r3 = 0, x87r4 = 0, x87r5 = 0, x87r6 = 0, x87r7 = 0;\n"
               "\tuint32_t x87t = 0; bool x87f = true;\n"
               "\t(void)x87r0; (void)x87r1; (void)x87r2; (void)x87r3; (void)x87r4; (void)x87r5; (void)x87r6; (void)x87r7;\n"
               "\t(void)x87t; (void)x87f;\n";
    if (fuse_used_) out += "\tdouble x87ca = 0, x87cb = 0;\n\t(void)x87ca; (void)x87cb;\n";
    // code below the entry (a shared tail reached by a jump) is emitted first, so enter by label
    bool entry_first = !body.empty() && body.front() == entry;
    if (!entry_first) out += F("\tgoto loc_%08X;\n", entry);
    if (labels_.count(entry) && entry_first) out += F("loc_%08X:;\n", entry);
    out += body_;
    if (seh) out += "\t} catch (const X86Resume& r) {\n\t\tif (r.esp >= x86_frame) throw;\n\t\tx86_resume(ctx, base, r);\n\t}\n";
    // a body's end: reached after a catch (the continuation left the four in the context) or never
    if (reg) out += "\tX86_RRET_CTX;\n";
    out += "}\n";
    if (reg) {
        // the direct calls' entry (weak: a host definition of the function brings its own), the context entry, and
        // the weak entry everything else calls, as before
        const std::string n = FuncName(entry);
        out += F("%s(__reg__%s, __body__%s)\n", rinl ? "X86_REG_FWD_INL" : hot ? "X86_REG_FWD_HOT" : "X86_REG_FWD",
                 n.c_str(), n.c_str());
        out += F("%s(__imp__%s) { X86_CTX_CALL_BODY(__body__%s); }\n", hot ? "X86_GEN_FUNC_HOT" : "X86_GEN_FUNC",
                 n.c_str(), n.c_str());
        out += F("%s(%s, __imp__%s)\n\n", hot ? "X86_WEAK_FUNC_HOT" : "X86_WEAK_FUNC", n.c_str(), n.c_str());
        return out;
    }
    if (an_.cfg.trace.count(entry))
        out += F("X86_TRACED_FUNC(%s, __imp__%s, 0x%XU)\n\n", FuncName(entry).c_str(), FuncName(entry).c_str(), entry);
    else if (inl)  // weak and placed in its callers, an out-of-line copy behind x86_inline_on
        out += F("X86_WEAK_FUNC_INL(%s, __imp__%s)\n\n", FuncName(entry).c_str(), FuncName(entry).c_str());
    else  // weak, so a host function of the same name replaces it
        out += F("%s(%s, __imp__%s)\n\n", hot ? "X86_WEAK_FUNC_HOT" : "X86_WEAK_FUNC", FuncName(entry).c_str(),
                 FuncName(entry).c_str());
    return out;
}

int CodeGen::RetBytes(const std::vector<uint32_t>& body) const {
    int n = -1;
    for (uint32_t va : body) {
        const Insn* i = an_.InsnAt(va);
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!i || i->flow != Flow::Ret) continue;
        if (!an_.Decode(va, in, ops)) return -1;
        int k = in.operand_count_visible && ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE ? int(ops[0].imm.value.u) : 0;
        if (n >= 0 && n != k) return -1;
        n = k;
    }
    return n;
}

// (series a19) [xbe] esp_known: the bytes past the return address every ret of the function pops, when the function
// provably returns with esp where it found it (plus those bytes), else -1. A stack-height pass over its code: esp as an
// offset from its value at entry, and ebp's offset when ebp was set from esp (mov ebp, esp / lea ebp, [esp + k] /
// enter). push and pop move it by 4 (pushad/popad 32), add/sub esp with a constant by the constant, mov esp, ebp /
// lea esp, [ebp + k] / leave set it from a known ebp; a direct call to a function already proven moves it by that
// function's n; an indirect call, a kernel call or a call to an unproven function makes it unknown (and the last also
// ebp: the EH prolog sets its caller's frame pointer); any other write of esp, a pop of esp, a jump out of the code
// (a tail call, a shared tail, a kernel import, an indirect jump without a table), paths that meet with different known
// heights, or a ret with esp unknown or not at its entry value fail. Solved over the call graph by repeating
// (CodeGen::Run) until nothing more is proven. The SEH prolog and epilog, the EH prolog and alloca's probe fail by
// themselves (series a19's first rule, which counted only how esp was written, passed the SEH epilog's leave on its
// caller's frame: the PC check caught it). The PC build checks every call site this covers (X86_ESP_POST)
int CodeGen::EspRet(uint32_t entry, bool* touches, std::unordered_map<uint32_t, std::array<int32_t, 4>>* heights) const {
    const std::vector<uint32_t> body = an_.Body(entry);
    if (body.empty()) return -1;
    std::vector<uint32_t> sorted(body);
    std::sort(sorted.begin(), sorted.end());
    auto inside = [&](uint32_t va) { return std::binary_search(sorted.begin(), sorted.end(), va); };
    struct H {
        int32_t d = 0, e = 0;
        bool dk = true, ek = false;
    };
    std::unordered_map<uint32_t, H> st;
    std::vector<uint32_t> work;
    st[entry] = H{};
    work.push_back(entry);
    int n = -1;
    bool fail = false;
    auto flow_to = [&](uint32_t t, const H& h) {
        if (!inside(t)) {
            fail = true;
            return;
        }
        auto [it, fresh] = st.emplace(t, h);
        if (fresh) {
            work.push_back(t);
            return;
        }
        H& o = it->second;
        H m = o;
        if (o.dk && h.dk && o.d != h.d) fail = true;
        if (!h.dk) m.dk = false;
        if (o.ek && h.ek && o.e != h.e) m.ek = false;
        if (!h.ek) m.ek = false;
        if (m.dk != o.dk || m.ek != o.ek) {
            o = m;
            work.push_back(t);
        }
    };
    size_t steps = 0;
    while (!work.empty() && !fail && ++steps < 200000) {
        const uint32_t va = work.back();
        work.pop_back();
        H h = st[va];
        const Insn* i = an_.InsnAt(va);
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!i || !an_.Decode(va, in, ops)) return -1;
        const ZydisMnemonic m = in.mnemonic;
        const uint8_t vis = in.operand_count_visible;
        auto reg0 = [&](ZydisRegister r) { return vis >= 1 && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER && ops[0].reg.value == r; };
        auto imm1 = [&]() { return vis >= 2 && ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE; };
        const uint32_t fall = va + in.length;
        // (2026-11-30) [xbe] save_skip: the heights before this instruction, the last state the walk reached it in
        if (heights) (*heights)[va] = {h.d, h.dk ? 1 : 0, h.e, h.ek ? 1 : 0};
        // (2026-11-30) [xbe] ret_skip: does this instruction reach the return address's slot, entry offsets [0, 4)? With
        // the heights before it: a visible memory operand on esp or ebp that overlaps the slot, or one whose base height
        // is unknown or that is indexed (it could reach anywhere in the frame); a lea or a copy of esp that points into
        // the slot (an escape of its address); a pop, popad or popfd that reads at it. Implicit operands (a push's store,
        // a call's, a ret's read, which the recompiled ret never makes) are left out: the heights account for them
        if (touches && !*touches) {
            auto slot = [](int32_t a, int32_t size) { return a < 4 && a + size > 0; };
            for (uint8_t k = 0; k < vis && !*touches; k++) {
                const ZydisDecodedOperand& o = ops[k];
                if (o.type != ZYDIS_OPERAND_TYPE_MEMORY || o.mem.segment == ZYDIS_REGISTER_FS) continue;
                const bool on_esp = o.mem.base == ZYDIS_REGISTER_ESP, on_ebp = o.mem.base == ZYDIS_REGISTER_EBP;
                if (!on_esp && !on_ebp) continue;
                const bool known = on_esp ? h.dk : h.ek;
                if (!known || o.mem.index != ZYDIS_REGISTER_NONE) {
                    *touches = true;
                    break;
                }
                const int32_t a = (on_esp ? h.d : h.e) + int32_t(o.mem.disp.value);
                if (m == ZYDIS_MNEMONIC_LEA) {
                    if (a >= 0 && a < 4) *touches = true;  // a pointer to the slot
                } else if (slot(a, int32_t(o.size ? o.size / 8 : 4))) {
                    *touches = true;
                }
            }
            if (m == ZYDIS_MNEMONIC_MOV && vis >= 2 && ops[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                ops[1].reg.value == ZYDIS_REGISTER_ESP && !(h.dk && (h.d < 0 || h.d >= 4)))
                *touches = true;  // esp copied while it points at the slot (or unknown)
            if ((m == ZYDIS_MNEMONIC_POP || m == ZYDIS_MNEMONIC_POPAD || m == ZYDIS_MNEMONIC_POPFD) &&
                !(h.dk && h.d + (m == ZYDIS_MNEMONIC_POPAD ? 32 : 4) <= 0))
                *touches = true;  // a pop that reads at or above the slot
        }
        // the instruction's effect on the heights
        switch (m) {
            case ZYDIS_MNEMONIC_PUSH: h.d -= in.operand_width == 16 ? 2 : 4; break;
            case ZYDIS_MNEMONIC_POP:
                if (reg0(ZYDIS_REGISTER_ESP)) return -1;
                h.d += in.operand_width == 16 ? 2 : 4;
                if (reg0(ZYDIS_REGISTER_EBP)) h.ek = false;
                break;
            case ZYDIS_MNEMONIC_RET: break;  // its pop is the return: checked below (esp at its entry value)
            case ZYDIS_MNEMONIC_PUSHAD: h.d -= 32; break;
            case ZYDIS_MNEMONIC_POPAD: h.d += 32; h.ek = false; break;
            case ZYDIS_MNEMONIC_PUSHFD: h.d -= 4; break;
            case ZYDIS_MNEMONIC_POPFD: h.d += 4; break;
            case ZYDIS_MNEMONIC_ENTER:
                if (!imm1() && vis < 1) return -1;
                h.d -= 4;
                h.e = h.d;
                h.ek = h.dk;
                h.d -= int32_t(ops[0].imm.value.u);
                break;
            case ZYDIS_MNEMONIC_LEAVE:
                h.dk = h.ek;
                h.d = h.e + 4;
                h.ek = false;
                break;
            case ZYDIS_MNEMONIC_CALL:
                if (i->flow == Flow::Call && i->target == fall) {
                    h.d -= 4;  // call $+5: a push of the return address only
                } else if (i->flow == Flow::Call && an_.functions.count(i->target)) {
                    auto er = esp_ret_.find(i->target);
                    if (er != esp_ret_.end()) {
                        h.d += er->second;
                    } else {
                        h.dk = false;
                        h.ek = false;
                    }
                } else {
                    h.dk = false;  // indirect, kernel, or a call to an address no function starts at
                }
                break;
            default: {
                // other writes of esp and ebp
                for (uint8_t k = 0; k < in.operand_count; k++) {
                    const ZydisDecodedOperand& o = ops[k];
                    if (o.type != ZYDIS_OPERAND_TYPE_REGISTER || !(o.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE)) continue;
                    if (o.reg.value == ZYDIS_REGISTER_ESP || o.reg.value == ZYDIS_REGISTER_SP) {
                        if (k != 0) return -1;
                        if ((m == ZYDIS_MNEMONIC_ADD || m == ZYDIS_MNEMONIC_SUB) && imm1() && o.reg.value == ZYDIS_REGISTER_ESP) {
                            const int32_t v = int32_t(ops[1].imm.value.s);
                            h.d += m == ZYDIS_MNEMONIC_ADD ? v : -v;
                        } else if (m == ZYDIS_MNEMONIC_AND && imm1()) {
                            h.dk = false;  // aligned: known again only from ebp
                        } else if (m == ZYDIS_MNEMONIC_MOV && ops[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                                   ops[1].reg.value == ZYDIS_REGISTER_EBP) {
                            h.dk = h.ek;
                            h.d = h.e;
                        } else if (m == ZYDIS_MNEMONIC_LEA && ops[1].mem.index == ZYDIS_REGISTER_NONE &&
                                   ops[1].mem.base == ZYDIS_REGISTER_EBP) {
                            h.dk = h.ek;
                            h.d = h.e + int32_t(ops[1].mem.disp.value);
                        } else if (m == ZYDIS_MNEMONIC_LEA && ops[1].mem.index == ZYDIS_REGISTER_NONE &&
                                   ops[1].mem.base == ZYDIS_REGISTER_ESP) {
                            h.d += int32_t(ops[1].mem.disp.value);
                        } else {
                            return -1;
                        }
                    } else if (o.reg.value == ZYDIS_REGISTER_EBP || o.reg.value == ZYDIS_REGISTER_BP) {
                        if (k == 0 && m == ZYDIS_MNEMONIC_MOV && ops[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                            ops[1].reg.value == ZYDIS_REGISTER_ESP) {
                            h.e = h.d;
                            h.ek = h.dk;
                        } else if (k == 0 && m == ZYDIS_MNEMONIC_LEA && ops[1].mem.index == ZYDIS_REGISTER_NONE &&
                                   ops[1].mem.base == ZYDIS_REGISTER_ESP) {
                            h.e = h.d + int32_t(ops[1].mem.disp.value);
                            h.ek = h.dk;
                        } else {
                            h.ek = false;
                        }
                    }
                }
                break;
            }
        }
        // where control goes
        switch (i->flow) {
            case Flow::Ret: {
                if (!h.dk || h.d != 0) return -1;
                const int k = vis && ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE ? int(ops[0].imm.value.u) : 0;
                if (n >= 0 && n != k) return -1;
                n = k;
                break;
            }
            case Flow::Jmp: flow_to(i->target, h); break;
            case Flow::Jcc: flow_to(i->target, h); flow_to(fall, h); break;
            case Flow::JmpIndirect: {
                auto jt = an_.jump_tables.find(va);
                if (jt == an_.jump_tables.end()) return -1;
                for (uint32_t t : jt->second.targets) flow_to(t, h);
                break;
            }
            case Flow::Normal:
            case Flow::Call:
            case Flow::CallIndirect: flow_to(fall, h); break;
            default: return -1;
        }
    }
    if (fail || !work.empty()) return -1;
    return n;
}

// (2026-11-30) [xbe] save_skip: in a function that keeps registers in host locals (mask, as CsrApply), the prologue's
// pushes of those registers' entry values (in the straight run from the entry, before any write of the register, the
// first of each) whose slots nothing reads but pops of the same register at that height, nothing else writes, and
// nothing points into. The function must be regular (EspRet), have no SEH frame (its handler's continuation pops these
// slots itself) and not be a branch target at its entry. A visible memory operand on esp or ebp of unknown height or
// with an index, or a leave whose pop reaches a slot, drops the candidates it may reach. pushes and pops: instruction
// address -> register (0 ebx, 1 esi, 2 edi, 3 ebp)
void CodeGen::SaveSlots(uint32_t entry, uint8_t mask, std::map<uint32_t, int>& pushes, std::map<uint32_t, int>& pops) const {
    pushes.clear();
    pops.clear();
    if (!mask || !esp_ret_.count(entry)) return;
    const std::vector<uint32_t> body = an_.Body(entry);
    std::set<uint32_t> in_body(body.begin(), body.end());
    std::set<uint32_t> targets;
    for (uint32_t va : body) {
        const Insn* i = an_.InsnAt(va);
        if (!i) return;
        if (i->flow == Flow::Jcc || i->flow == Flow::Jmp) targets.insert(i->target);
        if (i->flow == Flow::JmpIndirect)
            if (auto jt = an_.jump_tables.find(va); jt != an_.jump_tables.end())
                targets.insert(jt->second.targets.begin(), jt->second.targets.end());
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!an_.Decode(va, in, ops)) return;
        if (in.mnemonic == ZYDIS_MNEMONIC_MOV && ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY &&
            ops[0].mem.segment == ZYDIS_REGISTER_FS)
            return;  // an SEH frame
    }
    if (targets.count(entry)) return;
    std::unordered_map<uint32_t, std::array<int32_t, 4>> hts;
    if (EspRet(entry, nullptr, &hts) < 0) return;
    auto reg_k = [](ZydisRegister r) -> int {
        switch (r) {
            case ZYDIS_REGISTER_EBX: case ZYDIS_REGISTER_BX: case ZYDIS_REGISTER_BL: case ZYDIS_REGISTER_BH: return 0;
            case ZYDIS_REGISTER_ESI: case ZYDIS_REGISTER_SI: return 1;
            case ZYDIS_REGISTER_EDI: case ZYDIS_REGISTER_DI: return 2;
            case ZYDIS_REGISTER_EBP: case ZYDIS_REGISTER_BP: return 3;
            default: return -1;
        }
    };
    auto full32 = [](ZydisRegister r) {
        return r == ZYDIS_REGISTER_EBX || r == ZYDIS_REGISTER_ESI || r == ZYDIS_REGISTER_EDI || r == ZYDIS_REGISTER_EBP;
    };
    struct Cand {
        int k;
        uint32_t push;
        int32_t slot;
        bool ok;
        std::vector<uint32_t> pop_vas;
    };
    std::vector<Cand> cands;
    // the prologue: from the entry along the fall-through, to the first transfer, branch target or unknown height
    uint8_t written = 0;
    for (uint32_t va = entry; in_body.count(va);) {
        if (va != entry && targets.count(va)) break;
        const Insn* i = an_.InsnAt(va);
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!i || !an_.Decode(va, in, ops)) break;
        auto it = hts.find(va);
        if (it == hts.end() || !it->second[1]) break;
        if (in.mnemonic == ZYDIS_MNEMONIC_PUSH && in.operand_count_visible == 1 && in.operand_width == 32 &&
            ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER && full32(ops[0].reg.value)) {
            const int k = reg_k(ops[0].reg.value);
            bool dup = false;
            for (auto& c : cands) dup |= c.k == k;
            if (k >= 0 && ((mask >> k) & 1) && !((written >> k) & 1) && !dup)
                cands.push_back({k, va, it->second[0] - 4, true, {}});
        }
        for (uint8_t o = 0; o < in.operand_count; o++)
            if (ops[o].type == ZYDIS_OPERAND_TYPE_REGISTER && (ops[o].actions & ZYDIS_OPERAND_ACTION_MASK_WRITE))
                if (const int k = reg_k(ops[o].reg.value); k >= 0) written |= uint8_t(1u << k);
        if (i->flow != Flow::Normal || in.mnemonic == ZYDIS_MNEMONIC_PUSHAD || in.mnemonic == ZYDIS_MNEMONIC_POPAD) break;
        va += in.length;
    }
    if (cands.empty()) return;
    // every reached instruction: nothing but the candidate's own push and its register's pops reaches its slot
    auto overlap = [](int32_t a, int32_t n, int32_t s) { return a < s + 4 && a + n > s; };
    for (uint32_t va : body) {
        auto it = hts.find(va);
        if (it == hts.end()) continue;  // not reached
        const int32_t d = it->second[0], e = it->second[2];
        const bool dk = it->second[1] != 0, ek = it->second[3] != 0;
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!an_.Decode(va, in, ops)) return;
        const ZydisMnemonic m = in.mnemonic;
        const uint8_t vis = in.operand_count_visible;
        for (auto& c : cands) {
            if (!c.ok || va == c.push) continue;
            const int32_t s = c.slot;
            for (uint8_t k = 0; k < vis && c.ok; k++) {
                const ZydisDecodedOperand& o = ops[k];
                if (o.type != ZYDIS_OPERAND_TYPE_MEMORY || o.mem.segment == ZYDIS_REGISTER_FS) continue;
                const bool on_esp = o.mem.base == ZYDIS_REGISTER_ESP, on_ebp = o.mem.base == ZYDIS_REGISTER_EBP;
                if (!on_esp && !on_ebp) continue;
                if (!(on_esp ? dk : ek) || o.mem.index != ZYDIS_REGISTER_NONE) {
                    c.ok = false;
                    break;
                }
                const int32_t a = (on_esp ? d : e) + int32_t(o.mem.disp.value);
                if (m == ZYDIS_MNEMONIC_LEA ? (a >= s && a < s + 4) : overlap(a, int32_t(o.size ? o.size / 8 : 4), s))
                    c.ok = false;
            }
            if (!c.ok) continue;
            if (m == ZYDIS_MNEMONIC_MOV && vis >= 2 && ops[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                ops[1].reg.value == ZYDIS_REGISTER_ESP && !(dk && (d < s || d >= s + 4)))
                c.ok = false;  // esp copied while it points into the slot
            // the implicit stores below esp: a push, a call's return address, pushad, pushfd, enter
            if (m == ZYDIS_MNEMONIC_PUSH || m == ZYDIS_MNEMONIC_PUSHFD || m == ZYDIS_MNEMONIC_CALL ||
                m == ZYDIS_MNEMONIC_PUSHAD || m == ZYDIS_MNEMONIC_ENTER) {
                const int32_t n = m == ZYDIS_MNEMONIC_PUSHAD ? 32 : in.operand_width == 16 ? 2 : 4;
                if (!dk || overlap(d - n, n, s) || m == ZYDIS_MNEMONIC_ENTER) c.ok = false;
            }
            // the reads at esp: a pop of the same register at the slot is its restore; any other read of it is not
            if (m == ZYDIS_MNEMONIC_POP) {
                const int32_t n = in.operand_width == 16 ? 2 : 4;
                if (!dk) {
                    c.ok = false;
                } else if (overlap(d, n, s)) {
                    if (d == s && n == 4 && vis == 1 && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                        full32(ops[0].reg.value) && reg_k(ops[0].reg.value) == c.k)
                        c.pop_vas.push_back(va);
                    else
                        c.ok = false;
                }
            }
            if ((m == ZYDIS_MNEMONIC_POPAD || m == ZYDIS_MNEMONIC_POPFD) &&
                (!dk || overlap(d, m == ZYDIS_MNEMONIC_POPAD ? 32 : 4, s)))
                c.ok = false;
            if (m == ZYDIS_MNEMONIC_LEAVE && (!ek || overlap(e, 4, s))) c.ok = false;  // its pop reads at ebp's height
        }
    }
    for (auto& c : cands) {
        if (!c.ok) continue;
        pushes[c.push] = c.k;
        for (uint32_t p : c.pop_vas) pops[p] = c.k;
    }
}

bool CodeGen::CheckHooks(const std::vector<uint32_t>& funcs) const {
    bool ok = true;
    auto fail = [&](const Hook& h, uint32_t f, const char* why) {
        std::fprintf(stderr, "[[hook]] %s at %08X%s: %s\n", h.call.c_str(), h.at, f ? F(" in %s", FuncName(f).c_str()).c_str() : "",
                     why);
        ok = false;
    };
    std::set<uint32_t> placed;
    for (uint32_t f : funcs) {
        std::vector<uint32_t> body = an_.Body(f);
        std::set<uint32_t> in(body.begin(), body.end());
        for (uint32_t va : body)
            for (auto [it, e] = an_.cfg.hooks.equal_range(va); it != e; ++it) {
                const Hook& h = it->second;
                Flow flow = an_.InsnAt(va)->flow;
                placed.insert(va);
                if (h.after && flow != Flow::Normal && flow != Flow::Call && flow != Flow::CallIndirect)
                    fail(h, f, "after = true on a control transfer");
                for (auto* x : {&h.on_true, &h.on_false}) {
                    if (x->ret && RetBytes(body) < 0)
                        fail(h, f, "\"ret\" needs a function with one ret form, name an address instead");
                    if (x->set && !x->ret && !in.count(x->to)) fail(h, f, "jump target is not an instruction of the function");
                }
            }
    }
    std::map<std::string, bool> kind;
    for (auto& [va, h] : an_.cfg.hooks) {
        if (!placed.count(va)) fail(h, 0, "not an instruction in a recompiled function");
        bool ident = !h.call.empty() && !std::isdigit((unsigned char)h.call[0]);
        for (char c : h.call) ident &= std::isalnum((unsigned char)c) || c == '_';
        if (!ident) fail(h, 0, "call is not an identifier");
        if (auto [k, fresh] = kind.emplace(h.call, h.Returns()); !fresh && k->second != h.Returns())
            fail(h, 0, "call used both with and without on_true/on_false");
    }
    return ok;
}

// the hook sees guest flags in ctx and may change them, so they are stored before and reloaded after
void CodeGen::EmitHooks(uint32_t va, bool after) {
    for (auto [it, e] = an_.cfg.hooks.equal_range(va); it != e; ++it) {
        const Hook& h = it->second;
        if (h.after != after) continue;
        auto leave = [&](const Hook::Exit& x) {
            if (x.ret) return F("ctx.esp += %d; /*RET*/return;", 4 + ret_bytes_);  // return address plus the ret n bytes
            return (x.to <= va ? std::string("X86_BARRIER(); ") : std::string()) + Target(x.to);
        };
        Line("\tX86_SAVE_FLAGS();");
        // /*VRL*/: [xbe] vol_locals reloads its locals there (the hook may change the registers)
        std::string reload = "cf = ctx.cf; zf = ctx.zf; sf = ctx.sf; of = ctx.of; pf = ctx.pf; /*VRL*/";
        if (!h.Returns()) {
            Line(F("\t%s(ctx, base); %s", h.call.c_str(), reload.c_str()));
        } else {
            std::string s = F("\t{ bool hook = %s(ctx, base); %s", h.call.c_str(), reload.c_str());
            if (h.on_true.set) s += " if (hook) { " + leave(h.on_true) + " }";
            if (h.on_false.set) s += (h.on_true.set ? " else { " : " if (!hook) { ") + leave(h.on_false) + " }";
            Line(s + " }");
        }
        pending_.valid = false;
        fuse_stage_ = 0;
    }
}

bool CodeGen::Run() {
    // MP2-nx: RECOMP_X87_CACHE=0 emits the x87 stack through ctx at every instruction, as before the block cache
    if (const char* e = std::getenv("RECOMP_X87_CACHE")) xc_enabled_ = std::string(e) != "0";
    std::printf("x87 block cache: %s\n", xc_enabled_ ? "on" : "off");
    // MPayne-nx: RECOMP_X87_FUSE=0 emits the jumps after fnstsw ax / test ah through the flags, as before
    if (const char* e = std::getenv("RECOMP_X87_FUSE")) fuse_enabled_ = std::string(e) != "0";
    if (!xc_enabled_) fuse_enabled_ = false;  // only the cached path keeps the compare's values
    if (const char* e = std::getenv("RECOMP_X87_FUSE_CHECK")) fuse_check_ = fuse_enabled_ && std::string(e) == "1";
    // MPayne-nx: RECOMP_ADDR64=0 builds every guest address as a 32-bit sum, as before (AddrExpr)
    if (const char* e = std::getenv("RECOMP_ADDR64")) addr64_enabled_ = std::string(e) != "0";
    std::printf("64-bit register + displacement addresses: %s\n", addr64_enabled_ ? "on" : "off");
    std::printf("x87 compare fusion: %s%s\n", fuse_enabled_ ? "on" : "off", fuse_check_ ? " (checked against the flags)" : "");
    std::vector<uint32_t> funcs(an_.functions.begin(), an_.functions.end());
    std::sort(funcs.begin(), funcs.end());
    if (!an_.cfg.hooks.empty() && !CheckHooks(funcs)) return false;
    // (series a19) [xbe] esp_known: the functions with a regular stack and what their rets pop
    // (a function is proven once its callees are: repeated until a pass proves nothing more)
    // (2026-11-30) also for [xbe] ret_skip, which needs the same heights (the call sites use them only under esp_known)
    if ((an_.cfg.esp_known || (an_.cfg.ret_skip && an_.cfg.reg_calls) || an_.cfg.save_skip) && an_.cfg.vol_locals) {
        int rounds = 0;
        for (bool more = true; more && rounds < 40; rounds++) {
            more = false;
            for (uint32_t f : funcs) {
                if (esp_ret_.count(f)) continue;
                if (const int n = EspRet(f); n >= 0) {
                    esp_ret_[f] = n;
                    more = true;
                }
            }
        }
        std::printf("esp_known: %zu functions proven in %d passes\n", esp_ret_.size(), rounds);
    }
    // (2026-11-30) [xbe] ret_skip: the regular functions that never reach their return address's slot, have no hook and
    // are not bound by name by the host (an HLE function's logs name their caller from that slot)
    if (an_.cfg.ret_skip && an_.cfg.reg_calls && an_.cfg.vol_locals) {
        std::set<uint32_t> named;
        for (auto& [name, va] : an_.cfg.symbols)
            if (va) named.insert(va);
        for (uint32_t f : funcs) {
            if (!esp_ret_.count(f) || named.count(f) || !RegCall(f)) continue;
            bool hooked = false;
            if (!an_.cfg.hooks.empty())
                for (uint32_t va : an_.Body(f))
                    if (an_.cfg.hooks.count(va)) hooked = true;
            if (hooked) continue;
            bool touches = false;
            if (EspRet(f, &touches) >= 0 && !touches) ret_free_.insert(f);
        }
        std::printf("ret_skip: %zu of %zu regular functions never reach their return address's slot\n", ret_free_.size(),
                    esp_ret_.size());
    }

    // symbols the host binds to by name; one missing from this image gets a placeholder address whose
    // recompiled body traps, so the host override still links
    std::string syms = "#pragma once\n";
    syms += F("#define IMAGE_XBE \"%s\"\n", fs::path(an_.cfg.xbe_path).filename().string().c_str());
    std::vector<uint32_t> absent;
    for (auto& [name, va] : an_.cfg.symbols) {
        uint32_t a = va ? va : 0xFFFF0000u + uint32_t(absent.size());
        if (!va) absent.push_back(a);
        syms += F("#define SYM_%s %08X\n#define HAS_%s %d\n", name.c_str(), a, name.c_str(), va ? 1 : 0);
    }
    for (auto& [name, va] : an_.cfg.data) syms += F("#define SYM_%s %08X\n#define HAS_%s %d\n", name.c_str(), va, name.c_str(), va ? 1 : 0);
    for (auto& [name, v] : an_.cfg.layout) syms += F("#define XDK_%s 0x%X\n", name.c_str(), v);
    // argument maps, one X(name, location...) row each; xdk/hle.h makes the table
    if (!an_.cfg.abi.empty()) {
        syms += "#define IMAGE_ABI(X)";
        for (auto& [name, locs] : an_.cfg.abi) {
            syms += " \\\n\tX(" + name;
            for (auto& l : locs) syms += ", " + l;
            syms += ")";
        }
        syms += "\n";
    }
    WriteIfChanged(out_ / "image_symbols.h", syms);

    // shared declarations
    std::string shared = "#pragma once\n#include \"cpu/x86_ops.h\"\n\n";
    for (uint32_t f : funcs) shared += F("X86_EXTERN_FUNC(%s);\n", FuncName(f).c_str());
    for (uint32_t f : absent) shared += F("X86_EXTERN_FUNC(%s);\n", FuncName(f).c_str());
    // [xbe] reg_calls: the direct calls' entries
    for (uint32_t f : funcs)
        if (RegCall(f)) shared += F("X86_REG_EXTERN(__reg__%s);\n", FuncName(f).c_str());
    std::map<std::string, bool> hooks;
    for (auto& [va, h] : an_.cfg.hooks) hooks.emplace(h.call, h.Returns());
    for (auto& [name, returns] : hooks) shared += F("%s %s(X86Context& ctx, uint8_t* base);\n", returns ? "bool" : "void", name.c_str());
    WriteIfChanged(out_ / "x86_recomp_shared.h", shared);

    // partition by instruction count so the files compile in similar time
    size_t total = 0;
    std::vector<size_t> weight(funcs.size());
    for (size_t i = 0; i < funcs.size(); i++) {
        weight[i] = an_.Body(funcs[i]).size() + 8;
        total += weight[i];
    }
    uint32_t parts = std::max<uint32_t>(1, an_.cfg.partitions);
    size_t per = total / parts + 1;
    size_t fi = 0;
    for (uint32_t p = 0; p < parts; p++) {
        std::string text = "#include \"x86_recomp_shared.h\"\n\n";
        size_t acc = 0;
        while (fi < funcs.size() && (acc < per || p == parts - 1)) {
            text += EmitFunction(funcs[fi]);
            acc += weight[fi];
            fi++;
        }
        WriteIfChanged(out_ / F("x86_recomp.%u.cpp", p), text);
    }

    std::string map = "#include \"x86_recomp_shared.h\"\n\n";
    uint32_t lo = 0xFFFFFFFF, hi = 0;
    for (auto& s : an_.img.sections) {
        bool code = false;
        for (auto& n : an_.cfg.code_sections) code |= s.name == n;
        for (auto& pfx : an_.cfg.code_prefixes) code |= s.name.rfind(pfx, 0) == 0;
        if (!code) continue;
        lo = std::min(lo, s.va);
        hi = std::max(hi, s.va + s.rsize);
    }
    map += F("const uint32_t X86CodeBase = 0x%Xu;\nconst uint32_t X86CodeEnd = 0x%Xu;\n", lo, hi);
    map += F("const uint32_t X86ImageBase = 0x%Xu;\nconst uint32_t X86ImageEnd = 0x%Xu;\n", an_.img.base,
             an_.img.base + an_.img.image_size);
    map += F("const uint32_t X86EntryPoint = 0x%Xu;\nconst uint32_t X86KernelThunk = 0x%Xu;\n\n", an_.img.entry,
             an_.img.kernel_thunk);
    map += "const X86FuncMapping X86FuncMappings[] = {\n";
    for (uint32_t f : funcs) map += F("\t{0x%Xu, %s},\n", f, FuncName(f).c_str());
    map += "\t{0, nullptr},\n};\n";
    // [xbe] reg_icalls: the register entries of the measured indirect-call targets ([icall]) by guest address, for
    // x86_icall_reg's search. Only those: the table takes each entry's address, which keeps an out-of-line copy of it
    // (and of a body the inliner had placed in all its callers); with every function's entry listed the NRO grew
    // 3.4 MB (series a34, BN_ri). Any other target goes through the context
    std::set<uint32_t> itargets;
    if (an_.cfg.reg_icalls)
        for (auto& [site, targets] : an_.cfg.icall_predict)
            for (uint32_t t : targets) itargets.insert(t);
    map += "\nconst X86RegMapping X86RegMappings[] = {\n";
    uint32_t nreg = 0;
    for (uint32_t f : funcs)
        if (RegCall(f) && itargets.count(f) && !an_.continuations.count(f)) {
            map += F("\t{0x%Xu, __reg__%s},\n", f, FuncName(f).c_str());
            nreg++;
        }
    map += "\t{0, nullptr},\n};\n";
    map += F("const uint32_t X86RegMappingCount = %uu;\n", nreg);
    map += "\nconst uint32_t X86Continuations[] = {\n";
    for (uint32_t c : an_.continuations) map += F("\t0x%Xu,\n", c);
    map += "\t0,\n};\n";
    for (uint32_t f : absent) {
        map += F("\nX86_GEN_FUNC(__imp__%s) { x86_trap(ctx, 0x%Xu, \"not in this image\"); }\n", FuncName(f).c_str(), f);
        map += F("X86_WEAK_FUNC(%s, __imp__%s)\n", FuncName(f).c_str(), FuncName(f).c_str());
    }
    WriteIfChanged(out_ / "x86_func_mapping.cpp", map);

    std::string stats = F("functions %zu\ninstructions %zu\n", funcs.size(), insn_count_);
    if (fuse_enabled_) stats += F("x87 compare jumps fused %zu\n", fuse_count_);
    if (!an_.cfg.inline_funcs.empty())
        stats += F("functions inlined into their callers %zu of %zu listed\n", inline_count_, an_.cfg.inline_funcs.size());
    if (!an_.cfg.reg_inline.empty())
        stats += F("register-call bodies inlined into their callers %zu of %zu listed\n", reg_inline_count_,
                   an_.cfg.reg_inline.size());
    if (!an_.cfg.hot_funcs.empty())
        stats += F("functions placed in .text.hot %zu of %zu listed\n", hot_count_, an_.cfg.hot_funcs.size());
    if (!esp_ret_.empty())
        stats += F("functions with a regular stack (esp_known) %zu, direct call sites computing esp %zu\n", esp_ret_.size(),
                   esp_sites_);
    if (!an_.csr_locals.empty())
        stats += F("functions with registers in host locals (csr_locals) %zu of %zu eligible\n", csr_count_,
                   an_.csr_locals.size());
    if (reg_count_) stats += F("functions with a register entry (reg_calls) %zu, direct call sites using it %zu\n", reg_count_, reg_sites_);
    if (!ret_free_.empty())
        stats += F("functions that never reach their return address (ret_skip) %zu, direct call sites skipping its store %zu\n",
                   ret_free_.size(), ret_skip_sites_);
    if (save_funcs_)
        stats += F("functions with prologue saves not stored (save_skip) %zu: %zu saves, %zu restores\n", save_funcs_,
                   save_pushes_, save_pops_);
    if (reg_isites_ || reg_tails_)
        stats += F("indirect call sites through x86_icall_reg (reg_icalls) %zu, tail transfers between register entries %zu\n",
                   reg_isites_, reg_tails_);
    for (auto& [k, v] : unimpl_) stats += F("unimplemented %s %zu\n", k.c_str(), v);
    WriteIfChanged(out_ / "x86_recomp_stats.txt", stats);
    std::fprintf(stderr, "%s", stats.c_str());
    return true;
}
