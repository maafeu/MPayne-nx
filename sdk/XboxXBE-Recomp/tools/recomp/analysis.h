#pragma once
#include <Zydis/Zydis.h>

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "xbe/xbe.h"

struct Hook {
    struct Exit {
        bool set = false, ret = false;
        uint32_t to = 0;
    };
    uint32_t at = 0;
    std::string call;
    bool after = false;
    Exit on_true, on_false;
    bool Returns() const { return on_true.set || on_false.set; }
};

struct Config {
    std::string xbe_path;
    uint32_t title = 0, entry = 0;  // the image xbe_symbols wrote the config for, 0 = unchecked
    std::set<uint32_t> trace;       // functions whose calls and results are logged
    std::set<uint32_t> inline_funcs;  // [xbe] inline: placed in their callers (LTO), an out-of-line copy behind a flag
    // [xbe] reg_inline (MPayne-nx, 2026-12-01, series a44): register-call functions whose body and direct-call entry
    // are always_inline under LTO, so each direct call takes the body in place and keeps the register hand-over
    std::set<uint32_t> reg_inline;
    std::set<uint32_t> hot_funcs;     // [hot] funcs: placed together in .text.hot (the Switch's linker script)
    // [icall] "0xRETURN" = 0xTARGET or [0xTARGET, ...]: an indirect call site (the return address it pushes) and the
    // target(s) it nearly always reaches, each called directly when the pointer holds it (MPayne-nx, 2026-11-28; a list
    // from 2026-11-29: a site's usual target can differ from level to level)
    std::map<uint32_t, std::vector<uint32_t>> icall_predict;
    std::string out_dir;
    std::vector<std::string> code_sections;
    std::vector<std::string> code_prefixes;
    uint32_t partitions = 128;
    std::map<uint32_t, std::string> functions;  // extra entry points
    // names the host binds to: functions it replaces and data it reads; 0 = not in this image
    std::map<std::string, uint32_t> symbols, data;
    std::map<std::string, uint32_t> layout;     // XDK data layout, emitted as XDK_<name>
    std::map<std::string, std::vector<std::string>> abi;  // where a symbol takes each argument, emitted as IMAGE_ABI
    std::set<uint32_t> no_gap_fill;             // section starts to skip in gap fill
    std::vector<std::pair<uint32_t, uint32_t>> data_ranges;  // data inside code sections
    bool gap_fill = true;
    // MPayne-nx (2026-11-29): [xbe] csr_locals = true: functions the convention survey finds eligible keep ebx, esi,
    // edi and ebp in host locals across their calls (analysis.h, CsrSurvey; codegen_emit.cpp). Off by default
    bool csr_locals = false;
    // MPayne-nx (2026-11-29, series a16): [xbe] vol_locals = true: every function keeps eax, ecx, edx and esp in host
    // locals, written back to the context before each call and exit and read back after each call (codegen_emit.cpp)
    bool vol_locals = false;
    // (series a17) [xbe] vol_all = true (with vol_locals): ebx, esi, edi and ebp the same way where csr_locals does not
    // keep them in locals. Measured slower (Docks B-1 ABBA: 0.1.32 19.090 / 19.174, with it 19.364 / 19.279 ms): those
    // functions keep the four live across many calls, so the syncs at every call cost more than the stores they save.
    // Off; kept for trials (XBE_VOL_ALL=1)
    bool vol_all = false;
    // (series a19) [xbe] esp_known = true (with vol_locals): after a direct call to a function with a regular stack
    // (CodeGen::EspRet) the caller computes its esp instead of reading it back from the context. Off: about 0.01 ms in
    // Docks B-1 (ABBA with the two-deep prefetch 0.06 ms, the prefetch alone 0.05), not worth an analysis the game's
    // correctness would rest on; kept for trials (XBE_ESP_KNOWN=1; the PC build checks every site it covers)
    bool esp_known = false;
    // (2026-11-30) [xbe] reg_calls = true (with vol_locals): each function's body takes and returns eax/ecx/edx/esp in
    // host registers, and direct calls between recompiled functions use that entry (runtime/cpu/x86_ops.h, X86_BODY);
    // inlined and traced functions keep the context entry only. XBE_REG_CALLS=0/1 overrides it for a trial build
    bool reg_calls = false;
    // (2026-11-30) [xbe] reg_icalls = true (with reg_calls): indirect calls through x86_icall_reg (the target's register
    // entry when it has one) and tail transfers between two register entries pass the four in host registers too.
    // XBE_REG_ICALLS=0/1 overrides it for a trial build
    bool reg_icalls = false;
    // (2026-11-30) [xbe] ret_skip = true (with reg_calls): a direct call through a register entry moves esp past the
    // return address's slot without writing it when the callee provably never reads, writes or points at that slot
    // (CodeGen::EspRet's walk; no hook in it, not a function the host binds by name). XBE_RET_SKIP=0/1 for a trial
    bool ret_skip = false;
    // (2026-11-30) [xbe] save_skip = true (with csr_locals and vol_locals): in a function that keeps ebx/esi/edi/ebp in
    // host locals, a prologue push of such a register's untouched entry value moves esp without the store, and each pop
    // that reads that slot gives the register its entry value without the load, when nothing else reaches the slot
    // (CodeGen::SaveSlots). XBE_SAVE_SKIP=0/1 for a trial
    bool save_skip = false;
    bool pointer_seeds = true;
    std::multimap<uint32_t, Hook> hooks;
    std::map<uint32_t, uint32_t> function_ends;          // declared entries, exclusive decode limit or 0
    std::map<uint32_t, std::vector<uint32_t>> switches;  // indirect jmp to its targets
};

enum class Flow : uint8_t { Normal, Jcc, Jmp, JmpIndirect, Call, CallIndirect, Ret, Stop, Invalid };

struct Insn {
    uint8_t len = 0;
    Flow flow = Flow::Invalid;
    uint32_t target = 0;  // direct branch or call target
};

struct JumpTable {
    uint32_t insn = 0;   // the jmp
    uint32_t table = 0;  // dword table
    std::vector<uint32_t> targets;
    std::vector<uint32_t> slots;  // where each target was read
};

class Analysis {
public:
    Analysis(const xbe::Image& img, const Config& cfg);
    void Run();

    bool IsCode(uint32_t va) const { return va >= lo_ && va < hi_ && code_[va - lo_]; }
    bool Decode(uint32_t va, ZydisDecodedInstruction& insn, ZydisDecodedOperand* ops) const;
    const Insn* InsnAt(uint32_t va) const {
        auto it = insns_.find(va);
        return it == insns_.end() ? nullptr : &it->second;
    }

    const xbe::Image& img;
    const Config& cfg;
    uint32_t lo_ = 0, hi_ = 0;
    std::set<uint32_t> functions;
    std::unordered_map<uint32_t, JumpTable> jump_tables;  // keyed by jmp address
    std::unordered_map<uint32_t, Insn> insns_;
    std::set<uint32_t> continuations;  // where C++ catch blocks resume, reached by the CRT's jmp eax

    // body of a function: instruction addresses reachable without entering other entries
    std::vector<uint32_t> Body(uint32_t entry) const;

    // MPayne-nx (2026-11-29), a study (XBE_CSR_SURVEY=report path): which functions preserve ebx, esi, edi and ebp as
    // the x86 calling convention asks, which save them in a prologue and could keep them in host locals, and which
    // break the convention. Reads only; the generated code does not change
    // With locals set it also fills it with each function's registers that codegen may keep in host locals (bit 0 ebx,
    // 1 esi, 2 edi, 3 ebp); an empty path writes no report
    void CsrSurvey(const std::string& path, std::unordered_map<uint32_t, uint8_t>* locals = nullptr) const;
    std::unordered_map<uint32_t, uint8_t> csr_locals;  // filled when [xbe] csr_locals is on (main.cpp)

private:
    bool DecodeFlow(uint32_t va, Insn& out, JumpTable* jt);
    bool Walk(uint32_t entry, bool trusted, std::vector<uint32_t>* calls);
    void SeedPointers(bool late = false);
    bool PlausibleEntry(uint32_t va) const;
    void Adopt(const std::vector<uint32_t>& calls, bool trusted);
    void GapFill();
    void EhContinuations();
    void MakeFunction(uint32_t va);
    bool ReadTable(uint32_t jmp_va, const ZydisDecodedOperand& mem, JumpTable& jt);
    bool SledTable(uint32_t jmp_va, const uint32_t* ring, int nring, JumpTable& jt);

    ZydisDecoder dec_;
    std::vector<uint8_t> code_;   // 1 = byte belongs to a code section
    std::vector<uint8_t> cover_;  // 0 unknown, 1 insn start, 2 insn body, 3 data
    const uint8_t* Bytes(uint32_t va, uint32_t& avail) const;
};
