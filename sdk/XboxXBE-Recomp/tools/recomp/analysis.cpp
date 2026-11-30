#include "analysis.h"

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>

Analysis::Analysis(const xbe::Image& image, const Config& config) : img(image), cfg(config) {
    ZydisDecoderInit(&dec_, ZYDIS_MACHINE_MODE_LEGACY_32, ZYDIS_STACK_WIDTH_32);
    auto is_code = [&](const xbe::Section& s) {
        for (auto& n : cfg.code_sections)
            if (s.name == n) return true;
        for (auto& p : cfg.code_prefixes)
            if (s.name.rfind(p, 0) == 0) return true;
        return false;
    };
    lo_ = 0xFFFFFFFF;
    for (auto& s : img.sections)
        if (is_code(s)) {
            lo_ = std::min(lo_, s.va);
            hi_ = std::max(hi_, s.va + s.rsize);
        }
    code_.assign(hi_ - lo_, 0);
    cover_.assign(hi_ - lo_, 0);
    for (auto& s : img.sections)
        if (is_code(s))
            for (uint32_t i = 0; i < s.rsize; i++) code_[s.va - lo_ + i] = 1;
    for (auto& r : cfg.data_ranges)
        for (uint32_t a = r.first; a < r.second; a++)
            if (a >= lo_ && a < hi_) cover_[a - lo_] = 3;
}

const uint8_t* Analysis::Bytes(uint32_t va, uint32_t& avail) const {
    int64_t o = img.Offset(va);
    if (o < 0) return nullptr;
    const xbe::Section* s = img.SectionAt(va);
    uint32_t end = s ? s->va + s->rsize : va;
    avail = end > va ? end - va : 0;
    return img.file.data() + o;
}

bool Analysis::Decode(uint32_t va, ZydisDecodedInstruction& insn, ZydisDecodedOperand* ops) const {
    uint32_t avail = 0;
    const uint8_t* p = Bytes(va, avail);
    if (!p || !avail) return false;
    return ZYAN_SUCCESS(ZydisDecoderDecodeFull(&dec_, p, std::min<uint32_t>(avail, 15), &insn, ops));
}

bool Analysis::ReadTable(uint32_t jmp_va, const ZydisDecodedOperand& mem, JumpTable& jt) {
    jt.insn = jmp_va;
    jt.table = uint32_t(mem.mem.disp.value);
    for (uint32_t i = 0; i < 1024; i++) {
        uint32_t t;
        if (!img.Read32(jt.table + i * 4, t)) break;
        if (!IsCode(t)) {
            if (i == 0 && jt.table == uint32_t(mem.mem.disp.value)) {
                // index 0 unused, its slot overlaps code: the table proper starts one entry later
                jt.table += 4;
                i = uint32_t(-1);
                continue;
            }
            break;
        }
        if (i && jt.table + i * 4 >= lo_ && jt.table + i * 4 < hi_ && cover_[jt.table + i * 4 - lo_] == 1) break;
        jt.targets.push_back(t);
        jt.slots.push_back(jt.table + i * 4);
    }
    // "neg idx; jmp [idx*4 + table]" indexes a table that ends at its base
    uint32_t avail = 0;
    const uint8_t* p = Bytes(jmp_va - 2, avail);
    bool neg = p && avail >= 2 && p[0] == 0xF7 && (p[1] & 0xF8) == 0xD8 && ZYDIS_REGISTER_EAX + (p[1] & 7) == mem.mem.index;
    if (neg || jt.targets.empty()) {
        for (uint32_t i = 1; i < 64; i++) {
            uint32_t t;
            if (!img.Read32(uint32_t(mem.mem.disp.value) - i * 4, t) || !IsCode(t) || (t > jmp_va ? t - jmp_va : jmp_va - t) > 0x1000) break;
            jt.targets.push_back(t);
            jt.slots.push_back(uint32_t(mem.mem.disp.value) - i * 4);
        }
    }
    return !jt.targets.empty();
}

static bool IsCond(ZydisMnemonic m) {
    switch (m) {
        case ZYDIS_MNEMONIC_JB: case ZYDIS_MNEMONIC_JBE: case ZYDIS_MNEMONIC_JL: case ZYDIS_MNEMONIC_JLE:
        case ZYDIS_MNEMONIC_JNB: case ZYDIS_MNEMONIC_JNBE: case ZYDIS_MNEMONIC_JNL: case ZYDIS_MNEMONIC_JNLE:
        case ZYDIS_MNEMONIC_JNO: case ZYDIS_MNEMONIC_JNP: case ZYDIS_MNEMONIC_JNS: case ZYDIS_MNEMONIC_JNZ:
        case ZYDIS_MNEMONIC_JO: case ZYDIS_MNEMONIC_JP: case ZYDIS_MNEMONIC_JS: case ZYDIS_MNEMONIC_JZ:
        case ZYDIS_MNEMONIC_JCXZ: case ZYDIS_MNEMONIC_JECXZ: case ZYDIS_MNEMONIC_LOOP:
        case ZYDIS_MNEMONIC_LOOPE: case ZYDIS_MNEMONIC_LOOPNE:
            return true;
        default:
            return false;
    }
}

bool Analysis::DecodeFlow(uint32_t va, Insn& out, JumpTable* jt) {
    ZydisDecodedInstruction in;
    ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
    if (!Decode(va, in, ops)) return false;
    out.len = in.length;
    out.flow = Flow::Normal;
    out.target = 0;
    auto m = in.mnemonic;
    if (m == ZYDIS_MNEMONIC_CALL) {
        if (ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            out.flow = Flow::Call;
            out.target = uint32_t(va + in.length + ops[0].imm.value.s);
        } else {
            out.flow = Flow::CallIndirect;
        }
    } else if (m == ZYDIS_MNEMONIC_JMP) {
        if (ops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            out.flow = Flow::Jmp;
            out.target = uint32_t(va + in.length + ops[0].imm.value.s);
        } else {
            out.flow = Flow::JmpIndirect;
            if (jt && ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY && ops[0].mem.base == ZYDIS_REGISTER_NONE &&
                ops[0].mem.index != ZYDIS_REGISTER_NONE && ops[0].mem.scale == 4 && ops[0].mem.disp.has_displacement)
                ReadTable(va, ops[0], *jt);
        }
    } else if (IsCond(m)) {
        out.flow = Flow::Jcc;
        out.target = uint32_t(va + in.length + ops[0].imm.value.s);
    } else if (m == ZYDIS_MNEMONIC_RET) {
        out.flow = Flow::Ret;
    } else if (m == ZYDIS_MNEMONIC_IRETD || m == ZYDIS_MNEMONIC_IRET || m == ZYDIS_MNEMONIC_INT3 ||
               m == ZYDIS_MNEMONIC_HLT || m == ZYDIS_MNEMONIC_UD2 || m == ZYDIS_MNEMONIC_UD0 ||
               m == ZYDIS_MNEMONIC_UD1 || m == ZYDIS_MNEMONIC_INTO || m == ZYDIS_MNEMONIC_BOUND) {
        out.flow = Flow::Stop;
    } else if (in.meta.category == ZYDIS_CATEGORY_RET) {
        out.flow = Flow::Stop;  // far returns
    } else if (m == ZYDIS_MNEMONIC_JMP || in.meta.category == ZYDIS_CATEGORY_UNCOND_BR) {
        out.flow = Flow::Stop;  // far jumps
    }
    return true;
}

// "and r, mask; neg r; add r, end; jmp r": a jump back into a run of one byte instructions ending at end, as the
// MSVC memcpy tail copies its last dwords with a sled of movsd
bool Analysis::SledTable(uint32_t jmp_va, const uint32_t* ring, int nring, JumpTable& jt) {
    ZydisDecodedInstruction in;
    ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
    if (!Decode(jmp_va, in, ops) || ops[0].type != ZYDIS_OPERAND_TYPE_REGISTER) return false;
    ZydisRegister r = ops[0].reg.value;
    // add right before the jump, then neg and and further back past instructions that leave r alone
    const ZydisMnemonic want[3] = {ZYDIS_MNEMONIC_ADD, ZYDIS_MNEMONIC_NEG, ZYDIS_MNEMONIC_AND};
    uint32_t imm[3] = {};
    int k = 0;
    for (int back = 2; back <= std::min(nring, 8) && k < 3; back++) {
        if (!Decode(ring[(nring - back) & 7], in, ops)) return false;
        bool writes_r = ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                        ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LEGACY_32, ops[0].reg.value) == r;
        if (in.mnemonic == want[k] && writes_r && (k == 1 || ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE)) {
            imm[k] = k == 1 ? 0 : uint32_t(ops[1].imm.value.u);
            k++;
        } else if (writes_r || k == 0) {
            return false;
        }
    }
    if (k < 3) return false;
    if (imm[2] > 255) return false;
    jt.insn = jmp_va;
    for (uint32_t i = 0; i <= imm[2]; i++)
        if (IsCode(imm[0] - i)) jt.targets.push_back(imm[0] - i);
    return !jt.targets.empty();
}

bool Analysis::Walk(uint32_t entry, bool trusted, std::vector<uint32_t>* calls) {
    struct Pending {
        uint32_t va;
        Insn insn;
    };
    std::vector<Pending> local;
    std::unordered_map<uint32_t, uint8_t> seen;
    std::vector<JumpTable> tables;
    std::vector<uint32_t> found_calls;
    std::vector<uint32_t> work{entry};
    uint32_t stop = 0;
    if (auto e = cfg.function_ends.find(entry); e != cfg.function_ends.end()) stop = e->second;
    auto conflict = [&](uint32_t va, uint32_t len) {
        for (uint32_t i = 0; i < len; i++) {
            uint32_t a = va + i;
            if (!IsCode(a)) return true;
            uint8_t c = cover_[a - lo_];
            if (c == 3 || (c == 1 && i) || (c == 2)) return true;
        }
        return false;
    };
    while (!work.empty()) {
        uint32_t va = work.back();
        work.pop_back();
        uint32_t ring[8] = {};
        int nring = 0;
        for (;;) {
            if (insns_.count(va) || seen.count(va)) break;
            if ((va != entry && cfg.function_ends.count(va)) || (stop && va >= stop)) break;
            if (!IsCode(va)) {
                if (trusted) break;
                return false;
            }
            if (cover_[va - lo_] != 0 && (!trusted || cover_[va - lo_] == 3)) {
                if (trusted) break;
                return false;
            }
            Insn insn;
            JumpTable jt;
            if (!DecodeFlow(va, insn, &jt)) {
                if (!trusted) return false;
                insn.len = 1;
                insn.flow = Flow::Invalid;
                local.push_back({va, insn});
                seen[va] = 1;
                break;
            }
            if (stop && va + insn.len > stop) break;
            if (conflict(va, insn.len)) {
                // real control flow wins over a guessed entry decoded across these bytes: both decodes are kept
                bool data = false;
                for (uint32_t i = 0; i < insn.len; i++) data |= !IsCode(va + i) || cover_[va + i - lo_] == 3;
                if (!trusted) return false;
                if (data) break;
            }
            local.push_back({va, insn});
            seen[va] = 1;
            ring[nring++ & 7] = va;
            if (insn.flow == Flow::Call) {
                if (insn.target == va + insn.len) {
                    // call $+5 pushes eip only
                } else if (IsCode(insn.target)) {
                    found_calls.push_back(insn.target);
                } else if (!trusted) {
                    return false;
                }
            } else if (insn.flow == Flow::Jcc) {
                if (!IsCode(insn.target) && !trusted) return false;
                work.push_back(insn.target);
            } else if (insn.flow == Flow::Jmp) {
                if (!IsCode(insn.target) && !trusted) return false;
                work.push_back(insn.target);
                break;
            } else if (insn.flow == Flow::JmpIndirect) {
                if (auto s = cfg.switches.find(va); s != cfg.switches.end()) {
                    jt = JumpTable{va, 0, s->second, {}};
                    for (uint32_t t : jt.targets) work.push_back(t);
                    tables.push_back(jt);
                } else if (jt.targets.empty() && SledTable(va, ring, nring, jt)) {
                    for (uint32_t t : jt.targets) work.push_back(t);
                    tables.push_back(jt);
                } else if (!jt.targets.empty()) {
                    // bound the table from a preceding "cmp idx, n"
                    ZydisDecodedInstruction ji;
                    ZydisDecodedOperand jo[ZYDIS_MAX_OPERAND_COUNT];
                    Decode(va, ji, jo);
                    ZydisRegister idx = jo[0].mem.index;
                    uint32_t bound = 0;
                    uint32_t byte_table = 0;
                    ZydisRegister byte_idx = ZYDIS_REGISTER_NONE;
                    for (int k = 1; k < 4 && k < nring; k++) {
                        uint32_t pa = ring[(nring - 1 - k) & 7];
                        ZydisDecodedInstruction pi;
                        ZydisDecodedOperand po[ZYDIS_MAX_OPERAND_COUNT];
                        if (!Decode(pa, pi, po)) break;
                        if (pi.mnemonic == ZYDIS_MNEMONIC_MOVZX && po[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                            ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LEGACY_32, po[0].reg.value) == idx &&
                            po[1].type == ZYDIS_OPERAND_TYPE_MEMORY && po[1].size == 8 &&
                            po[1].mem.base != ZYDIS_REGISTER_NONE && po[1].mem.disp.has_displacement) {
                            byte_table = uint32_t(po[1].mem.disp.value);
                            byte_idx = po[1].mem.base;
                        }
                        if (pi.mnemonic == ZYDIS_MNEMONIC_CMP && po[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                            po[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                            ZydisRegister r = ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LEGACY_32, po[0].reg.value);
                            if (r == idx || r == byte_idx) bound = uint32_t(po[1].imm.value.u) + 1;
                            break;
                        }
                    }
                    if (bound && bound < 4096) {
                        uint32_t n = bound;
                        if (byte_table) {
                            uint32_t mx = 0;
                            for (uint32_t i = 0; i < bound; i++) {
                                int64_t o = img.Offset(byte_table + i);
                                if (o >= 0) mx = std::max<uint32_t>(mx, img.file[size_t(o)]);
                                if (byte_table + i >= lo_ && byte_table + i < hi_) cover_[byte_table + i - lo_] = 3;
                            }
                            n = mx + 1;
                        }
                        jt.targets.clear();
                        jt.slots.clear();
                        uint32_t base = uint32_t(ji.operand_count ? jo[0].mem.disp.value : jt.table);
                        for (uint32_t i = 0; i < n; i++) {
                            uint32_t t;
                            if (!img.Read32(base + i * 4, t)) break;
                            jt.targets.push_back(t);
                            jt.slots.push_back(base + i * 4);
                        }
                    }
                    if (!bound && byte_table) {
                        // unbounded index table: it runs while its bytes index the dword table
                        for (uint32_t a = byte_table; a >= lo_ && a < hi_ && a - byte_table < 4096 && cover_[a - lo_] == 0; a++) {
                            int64_t o = img.Offset(a);
                            if (o < 0 || img.file[size_t(o)] >= jt.targets.size()) break;
                            cover_[a - lo_] = 3;
                        }
                    }
                    for (uint32_t i = 0; i < jt.targets.size(); i++) {
                        uint32_t a = jt.slots[i];
                        if (a >= lo_ && a + 4 <= hi_)
                            for (int b = 0; b < 4; b++) cover_[a + b - lo_] = 3;
                        if (IsCode(jt.targets[i])) work.push_back(jt.targets[i]);
                    }
                    tables.push_back(jt);
                }
                break;
            } else if (insn.flow == Flow::Ret || insn.flow == Flow::Stop) {
                break;
            }
            va += insn.len;
            if (functions.count(va) && va != entry) break;  // fall into the next function
        }
    }
    for (auto& p : local) {
        insns_[p.va] = p.insn;
        if (p.va >= lo_ && p.va < hi_) {
            cover_[p.va - lo_] = 1;
            for (uint32_t i = 1; i < p.insn.len && p.va + i < hi_; i++) cover_[p.va + i - lo_] = 2;
        }
    }
    for (auto& t : tables) jump_tables[t.insn] = t;
    if (calls) calls->insert(calls->end(), found_calls.begin(), found_calls.end());
    return true;
}

// an untrusted entry must follow padding, a return or an unconditional jump
bool Analysis::PlausibleEntry(uint32_t va) const {
    const xbe::Section* sec = img.SectionAt(va);
    if (sec && sec->va == va) return true;
    auto byte = [&](uint32_t a) -> int {
        int64_t o = img.Offset(a);
        return o < 0 ? -1 : img.file[size_t(o)];
    };
    if (va >= lo_ && va < hi_ && cover_[va - lo_] == 1) {
        // inside decoded code: only right after a jmp, ret or padding
        int pb = byte(va - 1);
        if ((pb == 0xCC || pb == 0x90) && va > lo_ && cover_[va - 1 - lo_] == 0) return true;
        for (uint32_t n = 1; n <= 15 && va >= lo_ + n; n++) {
            auto it = insns_.find(va - n);
            if (it == insns_.end() || it->second.len != n) continue;
            Flow f = it->second.flow;
            if (f == Flow::Jmp || f == Flow::JmpIndirect || f == Flow::Ret || f == Flow::Stop) return true;
            int b = byte(va - n);
            return b == 0xCC || b == 0x90;
        }
        return false;
    }
    if (va > lo_ && cover_[va - 1 - lo_] == 3) return true;  // right after a jump table
    int p1 = byte(va - 1);
    if (p1 == 0xCC || p1 == 0x90 || p1 == 0xC3) return true;  // int3 or nop padding, ret
    if (byte(va - 3) == 0xC2 && byte(va - 1) == 0) return true;  // ret n, n below 256
    if (va >= lo_ + 5 && byte(va - 5) == 0xE9 && cover_[va - 5 - lo_] == 1) return true;  // jmp rel32
    if (va >= lo_ + 2 && byte(va - 2) == 0xEB && cover_[va - 2 - lo_] == 1) return true;  // jmp rel8
    if (byte(va - 6) == 0xFF && byte(va - 5) == 0x25) return true;  // jmp [import]
    if (byte(va - 2) == 0xFF && (byte(va - 1) & 0xF8) == 0xE0) return true;  // jmp reg
    for (uint32_t n = 1; n <= 15 && va >= lo_ + n; n++) {
        auto it = insns_.find(va - n);
        if (it == insns_.end() || it->second.len != n) continue;
        Flow f = it->second.flow;
        if (f == Flow::Jmp || f == Flow::JmpIndirect || f == Flow::Ret) return true;
    }
    return false;
}

void Analysis::Adopt(const std::vector<uint32_t>& calls, bool trusted) {
    std::deque<std::pair<uint32_t, bool>> q;
    for (uint32_t c : calls) q.push_back({c, trusted});
    while (!q.empty()) {
        auto [f, tr] = q.front();
        q.pop_front();
        if (functions.count(f)) continue;
        if (!IsCode(f)) continue;
        uint8_t cov = cover_[f - lo_];
        if (cov == 2 || cov == 3) continue;  // lands inside an instruction or data
        std::vector<uint32_t> more;
        if (cov == 1) {
            functions.insert(f);
            continue;
        }
        if (!Walk(f, tr, &more)) continue;
        functions.insert(f);
        for (uint32_t m : more) q.push_back({m, tr});
    }
}

void Analysis::SeedPointers(bool late) {
    std::vector<uint32_t> cands;
    std::set<uint32_t> vtable;  // runs of code pointers, entries even without padding before them
    for (auto& s : img.sections) {
        bool code = false;
        for (auto& n : cfg.code_sections) code |= s.name == n;
        for (auto& p : cfg.code_prefixes) code |= s.name.rfind(p, 0) == 0;
        uint32_t start = s.raw, end = s.raw + s.rsize;
        for (uint32_t o = start; o + 4 <= end; o += (code ? 1 : 4)) {
            uint32_t v = img.U32(o);
            if (!IsCode(v)) continue;
            if (code) continue;  // pointers inside code sections come only from jump tables
            cands.push_back(v);
            if ((o >= start + 4 && IsCode(img.U32(o - 4))) || (o + 8 <= end && IsCode(img.U32(o + 4)))) vtable.insert(v);
        }
    }
    std::sort(cands.begin(), cands.end());
    cands.erase(std::unique(cands.begin(), cands.end()), cands.end());
    size_t added = 0, rejected = 0;
    // late: seeds rejected before the code above them was decoded, then decoded as the tail of the function that
    // jumps to them. A conditional jump target is a label inside a function.
    std::set<uint32_t> labels;
    if (late)
        for (auto& [va, insn] : insns_)
            if (insn.flow == Flow::Jcc) labels.insert(insn.target);
    for (uint32_t c : cands) {
        if (functions.count(c)) continue;
        uint8_t cov = cover_[c - lo_];
        if (late) {
            if (cov == 1 && PlausibleEntry(c) && !labels.count(c)) {
                functions.insert(c);
                added++;
            }
            continue;
        }
        bool vt = vtable.count(c) != 0;
        if (cov == 1) {
            if (PlausibleEntry(c) || (vt && insns_.count(c))) {
                functions.insert(c);
                added++;
            } else {
                rejected++;
            }
            continue;
        }
        if (cov != 0 || !PlausibleEntry(c)) {
            rejected++;
            continue;
        }
        std::vector<uint32_t> calls;
        if (Walk(c, false, &calls)) {
            functions.insert(c);
            added++;
            Adopt(calls, false);
        } else {
            rejected++;
        }
    }
    if (late) std::fprintf(stderr, "late pointer seeds: %zu\n", added);
    else std::fprintf(stderr, "pointer seeds: %zu accepted, %zu rejected\n", added, rejected);
}

void Analysis::GapFill() {
    size_t added = 0;
    for (uint32_t va = lo_; va < hi_;) {
        if (!code_[va - lo_] || cover_[va - lo_] != 0) {
            va++;
            continue;
        }
        int64_t o = img.Offset(va);
        uint8_t b = o >= 0 ? img.file[size_t(o)] : 0;
        if (b == 0xCC || b == 0x90 || b == 0x00 || !PlausibleEntry(va)) {
            va++;
            continue;
        }
        std::vector<uint32_t> calls;
        if (Walk(va, false, &calls)) {
            functions.insert(va);
            added++;
            Adopt(calls, false);
        } else {
            va++;
        }
    }
    std::fprintf(stderr, "gap fill: %zu functions\n", added);
}

void Analysis::Run() {
    std::deque<uint32_t> q;
    q.push_back(img.entry);
    for (auto& f : cfg.functions) q.push_back(f.first);
    auto drain = [&] {
        while (!q.empty()) {
            uint32_t f = q.front();
            q.pop_front();
            if (functions.count(f) || !IsCode(f)) continue;
            functions.insert(f);
            std::vector<uint32_t> calls;
            Walk(f, true, &calls);
            q.insert(q.end(), calls.begin(), calls.end());
        }
    };
    drain();
    std::fprintf(stderr, "direct: %zu functions, %zu instructions\n", functions.size(), insns_.size());
    if (cfg.pointer_seeds) SeedPointers();
    if (cfg.gap_fill) GapFill();
    // immediates that point at code are callbacks: make sure they are entries
    size_t imm = 0;
    std::vector<uint32_t> extra;
    for (auto& [va, insn] : insns_) {
        if (insn.flow != Flow::Normal) continue;
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!Decode(va, in, ops)) continue;
        if (in.mnemonic != ZYDIS_MNEMONIC_PUSH && in.mnemonic != ZYDIS_MNEMONIC_MOV) continue;
        for (int i = 0; i < in.operand_count_visible; i++)
            if (ops[i].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                uint32_t v = uint32_t(ops[i].imm.value.u);
                if (IsCode(v) && !functions.count(v) && PlausibleEntry(v)) extra.push_back(v);
            }
    }
    std::sort(extra.begin(), extra.end());
    extra.erase(std::unique(extra.begin(), extra.end()), extra.end());
    for (uint32_t v : extra) {
        if (functions.count(v)) continue;
        uint8_t cov = cover_[v - lo_];
        if (cov == 1) {
            functions.insert(v);
            imm++;
        } else if (cov == 0) {
            std::vector<uint32_t> calls;
            if (Walk(v, false, &calls)) {
                functions.insert(v);
                imm++;
                Adopt(calls, false);
            }
        }
    }
    EhContinuations();
    // every direct call from decoded code names a function
    for (bool changed = true; changed;) {
        changed = false;
        std::vector<uint32_t> targets;
        for (auto& [va, insn] : insns_)
            if (insn.flow == Flow::Call && IsCode(insn.target) && !functions.count(insn.target)) targets.push_back(insn.target);
        for (uint32_t t : targets) {
            if (functions.count(t)) continue;
            uint8_t cov = cover_[t - lo_];
            if (cov == 2 || cov == 3) continue;
            std::vector<uint32_t> calls;
            if (cov == 0) Walk(t, true, &calls);
            functions.insert(t);
            changed = true;
        }
    }
    if (cfg.pointer_seeds) SeedPointers(true);
    size_t bytes = 0, overlaps = 0;
    for (auto& [va, insn] : insns_) {
        bytes += insn.len;
        for (uint32_t i = 1; i < insn.len; i++)
            if (insns_.count(va + i)) overlaps++;
    }
    std::fprintf(stderr, "overlapping decodes: %zu\n", overlaps);
    std::fprintf(stderr, "total: %zu functions, %zu instructions, %zu code bytes of %u, %zu jump tables, %zu callback entries\n",
                 functions.size(), insns_.size(), bytes, hi_ - lo_, jump_tables.size(), imm);
}

void Analysis::MakeFunction(uint32_t va) {
    if (functions.count(va) || !IsCode(va)) return;
    uint8_t cov = cover_[va - lo_];
    if (cov == 2 || cov == 3) return;
    std::vector<uint32_t> calls;
    if (cov == 0) Walk(va, true, &calls);
    functions.insert(va);
}

// MSVC C++ EH: a frame's handler thunk is "mov eax, FuncInfo; jmp __CxxFrameHandler". Its catch blocks and unwind
// actions are called through pointers, and a catch block returns in eax where its function resumes.
void Analysis::EhContinuations() {
    std::vector<uint32_t> thunks(functions.begin(), functions.end());
    size_t catches = 0;
    for (uint32_t f : thunks) {
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!Decode(f, in, ops) || in.mnemonic != ZYDIS_MNEMONIC_MOV || ops[0].type != ZYDIS_OPERAND_TYPE_REGISTER ||
            ops[0].reg.value != ZYDIS_REGISTER_EAX || ops[1].type != ZYDIS_OPERAND_TYPE_IMMEDIATE)
            continue;
        uint32_t info = uint32_t(ops[1].imm.value.u), magic = 0, max_state = 0, unwind = 0, tries = 0, map = 0;
        if (!Decode(f + in.length, in, ops) || in.mnemonic != ZYDIS_MNEMONIC_JMP) continue;
        // FuncInfo: magic, maxState, pUnwindMap, nTryBlocks, pTryBlockMap
        if (!img.Read32(info, magic) || magic < 0x19930520 || magic > 0x19930522) continue;
        img.Read32(info + 4, max_state);
        img.Read32(info + 8, unwind);
        img.Read32(info + 12, tries);
        img.Read32(info + 16, map);
        // unwind map entries are 8 bytes, the action at +4
        for (uint32_t i = 0; i < max_state && i < 4096; i++) {
            uint32_t action = 0;
            if (img.Read32(unwind + i * 8 + 4, action) && action) MakeFunction(action);
        }
        // try blocks are 20 bytes, nCatches at +12, handler array at +16; handlers are 16 bytes, the address at +12
        for (uint32_t t = 0; t < tries && t < 1024; t++) {
            uint32_t count = 0, handlers = 0;
            img.Read32(map + t * 20 + 12, count);
            img.Read32(map + t * 20 + 16, handlers);
            for (uint32_t h = 0; h < count && h < 64; h++) {
                uint32_t block = 0;
                if (!img.Read32(handlers + h * 16 + 12, block) || !IsCode(block)) continue;
                MakeFunction(block);
                // the block's rets are "mov eax, continuation; ret"
                std::vector<uint32_t> body = Body(block);
                for (size_t k = 1; k < body.size(); k++) {
                    const Insn* r = InsnAt(body[k]);
                    if (!r || r->flow != Flow::Ret || !Decode(body[k - 1], in, ops) || body[k - 1] + in.length != body[k]) continue;
                    if (in.mnemonic == ZYDIS_MNEMONIC_MOV && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                        ops[0].reg.value == ZYDIS_REGISTER_EAX && ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
                        IsCode(uint32_t(ops[1].imm.value.u))) {
                        uint32_t c = uint32_t(ops[1].imm.value.u);
                        MakeFunction(c);
                        if (functions.count(c)) continuations.insert(c);
                    }
                }
                catches++;
            }
        }
    }
    std::fprintf(stderr, "c++ eh: %zu catch blocks, %zu continuations\n", catches, continuations.size());
}

std::vector<uint32_t> Analysis::Body(uint32_t entry) const {
    std::vector<uint32_t> out;
    std::set<uint32_t> seen;
    std::vector<uint32_t> work{entry};
    uint32_t stop = 0;
    if (auto e = cfg.function_ends.find(entry); e != cfg.function_ends.end()) stop = e->second;
    while (!work.empty()) {
        uint32_t va = work.back();
        work.pop_back();
        if (seen.count(va)) continue;
        if (va != entry && functions.count(va)) continue;
        auto it = insns_.find(va);
        if (it == insns_.end()) continue;
        if (stop && va + it->second.len > stop) continue;
        seen.insert(va);
        out.push_back(va);
        const Insn& in = it->second;
        uint32_t next = va + in.len;
        switch (in.flow) {
            case Flow::Normal:
            case Flow::Call:
            case Flow::CallIndirect:
                work.push_back(next);
                break;
            case Flow::Jcc:
                work.push_back(next);
                work.push_back(in.target);
                break;
            case Flow::Jmp:
                work.push_back(in.target);
                break;
            case Flow::JmpIndirect: {
                auto jt = jump_tables.find(va);
                if (jt != jump_tables.end())
                    for (uint32_t t : jt->second.targets) work.push_back(t);
                break;
            }
            default:
                break;
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// MPayne-nx (2026-11-29): the calling-convention study (analysis.h). For each function and each of ebx, esi, edi and
// ebp, the set of states a path can be in at each instruction: E the register still holds its entry value, S that
// value was pushed (a save) and the register may hold anything, X it was changed with no save. A push in E saves (to
// S), a pop in S restores (to E), a write in E breaks (to X); a call to a function that does not preserve the register
// counts as a write. A ret reached in S or X, or a jump into another entry in X, means the function does not preserve
// it. Starting from "every function preserves all four", the program is run to a fixed point. A read in E (other
// than the save) means the function uses its caller's value: an input outside the convention.
// The saved state counts pushes of the same register on top of the save (S0, S1, S2), so a body that pushes and pops
// it again (around a loop, say) does not take the inner pop for the restore. The XDK's frame helpers act for their
// callers: the SEH prolog 0x2C89C8 saves all four (ebp is pointed at the new frame), the SEH epilog 0x2C8A01 restores
// them, the C++ EH prolog 0x2C96DC saves ebp the same way; so a call to one is a push or pop of those registers.
namespace {
enum : uint8_t { kCsrE = 1, kCsrS0 = 2, kCsrS1 = 4, kCsrS2 = 8, kCsrX = 16, kCsrS = kCsrS0 | kCsrS1 | kCsrS2 };
constexpr uint32_t kSehProlog = 0x2C89C8, kSehEpilog = 0x2C8A01, kEhProlog = 0x2C96DC;
const ZydisRegister kCsrReg[4] = {ZYDIS_REGISTER_EBX, ZYDIS_REGISTER_ESI, ZYDIS_REGISTER_EDI, ZYDIS_REGISTER_EBP};
const char* const kCsrName[4] = {"ebx", "esi", "edi", "ebp"};
int CsrIndex(ZydisRegister r) {
    if (r == ZYDIS_REGISTER_NONE) return -1;
    const ZydisRegister big = ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LEGACY_32, r);
    for (int i = 0; i < 4; i++)
        if (big == kCsrReg[i]) return i;
    return -1;
}
struct CsrEffect {
    uint8_t push = 0, pop = 0, read = 0, write = 0;  // masks over the four
    bool epilogue = false;  // a pop followed only by pops, esp adjustments and leave up to a ret
};
uint8_t CsrGet(uint32_t st, int k) { return uint8_t((st >> (5 * k)) & 31); }
uint8_t CsrPush(uint8_t x) { return x == kCsrE ? kCsrS0 : x == kCsrS0 ? kCsrS1 : x == kCsrS1 ? kCsrS2 : x; }
uint8_t CsrPop(uint8_t x) { return x == kCsrS0 ? kCsrE : x == kCsrS1 ? kCsrS0 : x == kCsrS2 ? kCsrS1 : kCsrX; }
std::string Fmt2(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}
}  // namespace

void Analysis::CsrSurvey(const std::string& path, std::unordered_map<uint32_t, uint8_t>* locals) const {
    std::unordered_map<uint32_t, CsrEffect> fx;
    fx.reserve(insns_.size());
    for (const auto& [va, info] : insns_) {
        ZydisDecodedInstruction in;
        ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
        if (!Decode(va, in, ops)) continue;
        CsrEffect e;
        const bool push = in.mnemonic == ZYDIS_MNEMONIC_PUSH, pop = in.mnemonic == ZYDIS_MNEMONIC_POP;
        if ((push || pop) && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER) {
            const int k = CsrIndex(ops[0].reg.value);
            if (k >= 0 && ops[0].reg.value == kCsrReg[k]) (push ? e.push : e.pop) |= uint8_t(1 << k);
        }
        if (in.mnemonic == ZYDIS_MNEMONIC_LEAVE) e.pop |= 8;  // mov esp, ebp; pop ebp
        if (e.pop) {  // the epilogue: straight-line code from here reaches a ret (or a jump into another entry, a tail
                      // call) with no push, call or other branch on the way (moves of a return value may sit between)
            uint32_t at = va + in.length;
            for (int n = 0; n < 16; n++) {
                ZydisDecodedInstruction ni;
                ZydisDecodedOperand nops[ZYDIS_MAX_OPERAND_COUNT];
                if (!Decode(at, ni, nops)) break;
                if (ni.mnemonic == ZYDIS_MNEMONIC_RET) {
                    e.epilogue = true;
                    break;
                }
                if (ni.mnemonic == ZYDIS_MNEMONIC_JMP && nops[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                    const uint32_t t = uint32_t(at + ni.length + nops[0].imm.value.s);
                    if (functions.count(t)) e.epilogue = true;
                    break;
                }
                const Insn* flow = InsnAt(at);
                if (!flow || flow->flow != Flow::Normal || ni.mnemonic == ZYDIS_MNEMONIC_PUSH ||
                    ni.mnemonic == ZYDIS_MNEMONIC_PUSHAD || ni.mnemonic == ZYDIS_MNEMONIC_PUSHFD)
                    break;
                at += ni.length;
            }
        }
        for (uint8_t i = 0; i < in.operand_count; i++) {
            const ZydisDecodedOperand& o = ops[i];
            if (o.type == ZYDIS_OPERAND_TYPE_REGISTER) {
                const int k = CsrIndex(o.reg.value);
                if (k < 0) continue;
                if (o.actions & ZYDIS_OPERAND_ACTION_MASK_READ) e.read |= uint8_t(1 << k);
                if (o.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE) e.write |= uint8_t(1 << k);
            } else if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) {
                int k = CsrIndex(o.mem.base);
                if (k >= 0) e.read |= uint8_t(1 << k);
                k = CsrIndex(o.mem.index);
                if (k >= 0) e.read |= uint8_t(1 << k);
            }
        }
        e.read &= uint8_t(~e.push);  // the save's read
        e.write &= uint8_t(~e.pop);  // the restore's write
        // no-ops that name a register as written: lea r, [r] (padding), mov r, r, xchg r, r
        if (in.operand_count >= 2 && ops[0].type == ZYDIS_OPERAND_TYPE_REGISTER) {
            const ZydisRegister r = ops[0].reg.value;
            const bool same_reg = ops[1].type == ZYDIS_OPERAND_TYPE_REGISTER && ops[1].reg.value == r;
            const bool lea_self = in.mnemonic == ZYDIS_MNEMONIC_LEA && ops[1].type == ZYDIS_OPERAND_TYPE_MEMORY &&
                                  ops[1].mem.base == r && ops[1].mem.index == ZYDIS_REGISTER_NONE && !ops[1].mem.disp.value;
            if (lea_self || (same_reg && (in.mnemonic == ZYDIS_MNEMONIC_MOV || in.mnemonic == ZYDIS_MNEMONIC_XCHG))) {
                const int k = CsrIndex(r);
                if (k >= 0) {
                    e.write &= uint8_t(~(1 << k));
                    e.read &= uint8_t(~(1 << k));  // (series a13) nor read: the value goes nowhere
                }
            }
            // (series a13) writes whose result does not depend on the register: xor r, r and sub r, r (zero), sbb r, r
            // (0 or -1 by the carry), or r, -1 and and r, 0. Zydis names the register as read too, which made a
            // continuation's "xor ebx, ebx" look like a read of the caller's ebx
            const bool imm = ops[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE;
            const bool idiom =
                (same_reg && (in.mnemonic == ZYDIS_MNEMONIC_XOR || in.mnemonic == ZYDIS_MNEMONIC_SUB ||
                              in.mnemonic == ZYDIS_MNEMONIC_SBB)) ||
                (imm && in.mnemonic == ZYDIS_MNEMONIC_OR && ops[1].imm.value.s == -1) ||
                (imm && in.mnemonic == ZYDIS_MNEMONIC_AND && ops[1].imm.value.s == 0);
            if (idiom && ops[0].size == 32) {
                const int k = CsrIndex(r);
                if (k >= 0) e.read &= uint8_t(~(1 << k));
            }
        }
        if (e.push || e.pop || e.read || e.write) fx.emplace(va, e);
    }
    std::vector<uint32_t> funcs(functions.begin(), functions.end());
    std::unordered_map<uint32_t, size_t> index;
    for (size_t i = 0; i < funcs.size(); i++) index[funcs[i]] = i;
    std::vector<std::vector<uint32_t>> bodies(funcs.size());
    for (size_t i = 0; i < funcs.size(); i++) bodies[i] = Body(funcs[i]);
    std::vector<uint32_t> called(funcs.size(), 0);  // direct call sites naming it
    for (const auto& [va, info] : insns_)
        if (info.flow == Flow::Call)
            if (auto it = index.find(info.target); it != index.end()) called[it->second]++;

    std::vector<uint8_t> own_reads(funcs.size(), 0);  // reads by the function's own instructions (not its callees')
    std::vector<uint8_t> preserves(funcs.size(), 0xF), reads(funcs.size(), 0), saves(funcs.size(), 0),
        tail_saved(funcs.size(), 0), root(funcs.size(), 0);
    std::vector<std::array<uint32_t, 4>> calls_saved(funcs.size());
    std::vector<std::string> why(funcs.size());
    struct EntryEdge {
        size_t from, to;
        uint8_t kind;  // 0 a fall into the entry, 1 a jump with all four at entry values, 2 a jump mid-frame
    };
    std::vector<EntryEdge> entry_edges;  // filled by the final pass
    const CsrEffect none;
    auto analyze = [&](size_t fi, bool final_pass) -> uint8_t {
        const uint32_t entry = funcs[fi];
        const std::vector<uint32_t>& body = bodies[fi];
        std::unordered_map<uint32_t, uint32_t> st;
        std::deque<uint32_t> work;
        const uint32_t all_e = uint32_t(kCsrE) | uint32_t(kCsrE) << 5 | uint32_t(kCsrE) << 10 | uint32_t(kCsrE) << 15;
        st[entry] = all_e;
        work.push_back(entry);
        uint8_t pres = 0xF, rd = 0, rd_own = 0, sv = 0, tail = 0;
        std::string reason;
        // what first took each register from E to X: 1 its own write, 2 its own pop of an unsaved register, 3 a call
        std::array<int, 4> cause{};
        std::array<uint32_t, 4> cause_at{}, cause_to{};
        auto in_body = [&](uint32_t va) { return std::binary_search(body.begin(), body.end(), va); };
        while (!work.empty()) {
            const uint32_t va = work.front();
            work.pop_front();
            const uint32_t s0 = st[va];
            const Insn& info = insns_.at(va);
            auto fit = fx.find(va);
            const CsrEffect& e = fit == fx.end() ? none : fit->second;
            uint8_t callee_pres = 0xF, callee_reads = 0, helper_push = 0, helper_pop = 0;
            if (info.flow == Flow::Call) {
                if (info.target == kSehProlog) helper_push = 0xF;
                else if (info.target == kSehEpilog) helper_pop = 0xF;
                else if (info.target == kEhProlog) helper_push = 8;
                else if (auto it = index.find(info.target); it != index.end()) {
                    callee_pres = preserves[it->second];
                    callee_reads = reads[it->second];
                }
            }
            uint32_t s1 = 0;
            for (int k = 0; k < 4; k++) {
                const uint8_t bit = uint8_t(1 << k), s = CsrGet(s0, k);
                uint8_t ns = 0;
                if ((e.read & bit) && (s & kCsrE)) { rd |= bit; rd_own |= bit; }
                if ((callee_reads & bit) && (s & kCsrE)) rd |= bit;
                for (uint8_t x : {kCsrE, kCsrS0, kCsrS1, kCsrS2, kCsrX}) {
                    if (!(s & x)) continue;
                    // a push saves only from E (in S it is an argument or a spill: data); a pop restores only in an
                    // epilogue (or the SEH epilog helper); any other pop is an ordinary write
                    const bool restore = ((e.pop & bit) && e.epilogue) || (helper_pop & bit);
                    if ((e.push | helper_push) & bit) {
                        if (x == kCsrE) sv |= bit;
                        ns |= x == kCsrE ? kCsrS0 : x;
                    } else if (restore) {
                        ns |= (x & kCsrS) ? kCsrE : kCsrX;
                        if (x == kCsrE && !cause[k]) { cause[k] = 2; cause_at[k] = va; }
                    } else if (e.pop & bit) {
                        ns |= x == kCsrE ? kCsrX : x;
                        if (x == kCsrE && !cause[k]) { cause[k] = 2; cause_at[k] = va; }
                    } else if ((e.write & bit) || !(callee_pres & bit)) {
                        ns |= x == kCsrE ? kCsrX : x;
                        if (x == kCsrE && !cause[k]) {
                            cause[k] = (e.write & bit) ? 1 : 3;
                            cause_at[k] = va;
                            cause_to[k] = info.target;
                        }
                    } else {
                        ns |= x;
                    }
                }
                s1 |= uint32_t(ns) << (5 * k);
            }
            if (info.flow == Flow::Ret)
                for (int k = 0; k < 4; k++)
                    if (CsrGet(s0, k) & (kCsrS | kCsrX)) {
                        if ((pres >> k) & 1) reason += Fmt2("%s: ret at %08X in %s; ", kCsrName[k], va, (CsrGet(s0, k) & kCsrX) ? "X" : "S");
                        pres &= uint8_t(~(1 << k));
                    }
            std::vector<uint32_t> next;
            const uint32_t fall = va + info.len;
            switch (info.flow) {
                case Flow::Normal: case Flow::Call: case Flow::CallIndirect: next.push_back(fall); break;
                case Flow::Jcc: next.push_back(fall); next.push_back(info.target); break;
                case Flow::Jmp: next.push_back(info.target); break;
                case Flow::JmpIndirect:
                    if (auto jt = jump_tables.find(va); jt != jump_tables.end()) next = jt->second.targets;
                    break;
                default: break;
            }
            for (uint32_t t : next) {
                // into another entry by a jump (a shared tail, an epilogue the generator split off, a tail call):
                // noted, and followed with this function's own state, since that code finishes this function's frame.
                // Falling into one (after a call that does not return, say) is the next function: not followed
                if (t != entry && functions.count(t)) {
                    // the edge into another entry, for telling pieces of functions from tail calls (below): a
                    // fall into it (kind 0), a jump with all four at their entry values (1: after this function's
                    // epilogue, a tail call), or a jump with a register saved or changed (2: mid-frame)
                    const bool falls_in = t == fall;
                    if (final_pass) {
                        bool all_e = true;
                        for (int k = 0; k < 4; k++)
                            if (CsrGet(s1, k) != kCsrE) all_e = false;
                        if (auto it = index.find(t); it != index.end())
                            entry_edges.push_back({fi, it->second, uint8_t(falls_in ? 0 : all_e ? 1 : 2)});
                    }
                    if (falls_in && info.flow != Flow::Jcc) continue;
                    for (int k = 0; k < 4; k++)
                        if (CsrGet(s1, k) & kCsrS) tail |= uint8_t(1 << k);
                }
                if (!in_body(t) && !insns_.count(t)) continue;
                auto [it, fresh] = st.emplace(t, s1);
                if (fresh) {
                    work.push_back(t);
                } else if ((it->second | s1) != it->second) {
                    it->second |= s1;
                    work.push_back(t);
                }
            }
        }
        if (final_pass) {
            reads[fi] = rd;
            own_reads[fi] = rd_own;
            saves[fi] = sv;
            tail_saved[fi] = tail;
            for (int k = 0; k < 4; k++)
                if (!((pres >> k) & 1) && cause[k])
                    reason += cause[k] == 3 ? Fmt2("[%s: call %08X at %08X] ", kCsrName[k], cause_to[k], cause_at[k])
                                            : Fmt2("[%s: own %s at %08X] ", kCsrName[k], cause[k] == 1 ? "write" : "pop",
                                                   cause_at[k]);
            why[fi] = reason;
            root[fi] = 0;
            for (int k = 0; k < 4; k++)
                if (!((pres >> k) & 1) && (cause[k] == 1 || cause[k] == 2)) root[fi] |= uint8_t(1 << k);
            for (int k = 0; k < 4; k++) calls_saved[fi][k] = 0;
            for (uint32_t va : body) {
                const Insn& info = insns_.at(va);
                if (info.flow != Flow::Call && info.flow != Flow::CallIndirect) continue;
                auto it = st.find(va);
                if (it == st.end()) continue;
                for (int k = 0; k < 4; k++) {
                    const uint8_t s = CsrGet(it->second, k);
                    if (s && !(s & ~kCsrS)) calls_saved[fi][k]++;
                }
            }
        } else {
            reads[fi] |= rd;
        }
        return pres;
    };
    int rounds = 0;
    for (bool changed = true; changed && rounds < 50; rounds++) {
        changed = false;
        for (size_t i = 0; i < funcs.size(); i++) {
            const uint8_t p = uint8_t(preserves[i] & analyze(i, false));
            if (p != preserves[i]) {
                preserves[i] = p;
                changed = true;
            }
        }
    }
    for (size_t i = 0; i < funcs.size(); i++) analyze(i, true);

    // per function: an exception frame (writes fs:[0], or calls the SEH / C++ EH prolog), a hook inside it, and the
    // registers its direct callees break or read
    std::vector<uint8_t> has_eh(funcs.size(), 0), has_hook(funcs.size(), 0), callee_breaks(funcs.size(), 0),
        callee_reads(funcs.size(), 0);
    for (size_t i = 0; i < funcs.size(); i++) {
        for (uint32_t va : bodies[i]) {
            // (series a32) only a hook with an exit (on_true / on_false) excludes: a plain one sees the function's
            // registers written back before it and the caller's put back after it (codegen_emit.cpp CsrApply, /*VRL*/),
            // as a runtime helper does; one with an exit may leave the function without its epilogue
            for (auto [h, e] = cfg.hooks.equal_range(va); h != e; ++h)
                if (h->second.Returns() || std::getenv("XBE_CSR_NO_HOOKS")) has_hook[i] = 1;
            const Insn& info = insns_.at(va);
            if (info.flow == Flow::Call) {
                if (info.target == kSehProlog || info.target == kEhProlog) has_eh[i] = 1;
                if (auto it = index.find(info.target); it != index.end()) {
                    callee_breaks[i] |= uint8_t(~preserves[it->second] & 0xF);
                    callee_reads[i] |= reads[it->second];
                }
                continue;
            }
            ZydisDecodedInstruction in;
            ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
            if (Decode(va, in, ops) && in.mnemonic == ZYDIS_MNEMONIC_MOV && ops[0].type == ZYDIS_OPERAND_TYPE_MEMORY &&
                ops[0].mem.segment == ZYDIS_REGISTER_FS)
                has_eh[i] = 1;
        }
    }
    // the registers each function may keep in host locals (codegen, [xbe] csr_locals): it saves and preserves the
    // register, reads no caller value, has no exception frame (its catch continuation reads the context) and no hook
    // (hooks read the context), is no catch continuation, and no direct callee breaks or reads the register.
    // Series a11 (the PC, the menu's first frames): a piece of a larger function that the generator split off as its
    // own entry (0xA9DA7) pushed the enclosing function's edi as an argument and popped the enclosing function's saved
    // edi in its epilogue, which the model above took for a save and its restore. So the save must be a real
    // prologue's: the push comes in straight-line code from the entry before any call, branch or other use of the
    // register; and the function must be no such piece: no other function jumps, branches or falls into its entry
    // (2026-11-29, after 0.1.29) a piece is an entry something falls into, or jumps into mid-frame (a register saved or
    // changed), or jumps into from a piece; an entry jumped to only after the jumper's epilogue, with all four at its
    // entry values, is a tail call's target, a function of its own (0.1.29 counted every jump target as a piece)
    std::vector<uint8_t> fragment(funcs.size(), 0), prologue_saves(funcs.size(), 0);
    for (const EntryEdge& e : entry_edges)
        if (e.kind != 1) fragment[e.to] = 1;
    // a catch continuation runs mid-frame although the model starts it at entry values: its "tail calls" count as
    // jumps from a piece
    for (size_t i = 0; i < funcs.size(); i++)
        if (continuations.count(funcs[i])) fragment[i] = 1;
    for (bool changed = true; changed;) {
        changed = false;
        for (const EntryEdge& e : entry_edges)
            if (e.kind == 1 && fragment[e.from] && !fragment[e.to]) {
                fragment[e.to] = 1;
                changed = true;
            }
    }
    for (size_t i = 0; i < funcs.size(); i++) {
        // the prologue: straight-line code from the entry, through the not-taken side of conditional branches (an
        // early exit before the saves, "shrink-wrapping"), up to the first call, jump or return
        uint8_t touched = 0;
        int steps = 0;
        for (uint32_t va = funcs[i]; steps < 64; steps++) {
            auto ii = insns_.find(va);
            if (ii == insns_.end() || (ii->second.flow != Flow::Normal && ii->second.flow != Flow::Jcc)) break;
            auto fit = fx.find(va);
            if (fit != fx.end()) {
                const CsrEffect& e = fit->second;
                prologue_saves[i] |= uint8_t(e.push & ~touched);
                touched |= uint8_t(e.push | e.pop | e.read | e.write);
            }
            va += ii->second.len;
        }
    }
    if (locals) {
        // (2026-11-29, series a13) an exception frame no longer excludes: the CRT reaches the function's frame through
        // its registration record (funclets and the continuation get ebp from it, the continuation esp too), the
        // continuation runs on the context as its own entry and ends the function (its epilogue pops the saved
        // registers from the guest stack), and the host frame runs nothing after x86_resume. MSVC treats ebx, esi
        // and edi as undefined at a continuation; what the continuations read at entry is reported here
        std::array<size_t, 4> cont_reads{};
        size_t conts = 0;
        for (size_t i = 0; i < funcs.size(); i++)
            if (continuations.count(funcs[i])) {
                conts++;
                for (int k = 0; k < 4; k++) cont_reads[k] += (own_reads[i] >> k) & 1;
                if ((own_reads[i] & 7) && std::getenv("XBE_CSR_CONT_LIST"))
                    std::fprintf(stderr, "csr continuation %08X reads %X itself (%X with its callees)\n", funcs[i],
                                 own_reads[i], reads[i]);
            }
        std::fprintf(stderr, "csr locals: %zu catch continuations read at entry by their own code: ebx %zu, esi %zu, edi %zu, ebp %zu\n",
                     conts, cont_reads[0], cont_reads[1], cont_reads[2], cont_reads[3]);
        std::array<size_t, 4> per{};
        size_t eh_kept = 0;
        for (size_t i = 0; i < funcs.size(); i++) {
            if (has_hook[i] || fragment[i] || continuations.count(funcs[i])) continue;
            if (has_eh[i] && std::getenv("XBE_CSR_NO_EH")) continue;
            const uint8_t m = uint8_t(preserves[i] & saves[i] & prologue_saves[i] & ~reads[i] & ~callee_breaks[i] &
                                      ~callee_reads[i] & 0xF);
            if (!m) continue;
            (*locals)[funcs[i]] = m;
            eh_kept += has_eh[i];
            for (int k = 0; k < 4; k++) per[k] += (m >> k) & 1;
        }
        std::fprintf(stderr, "csr locals: %zu functions keep registers in host locals (ebx %zu, esi %zu, edi %zu, ebp %zu), %zu of them with an exception frame\n",
                     locals->size(), per[0], per[1], per[2], per[3], eh_kept);
    }

    if (path.empty()) return;
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return;
    size_t n_called = 0;
    for (size_t i = 0; i < funcs.size(); i++) n_called += called[i] != 0;
    std::fprintf(f, "functions %zu (%zu named by a direct call), fixed point after %d rounds\n", funcs.size(), n_called, rounds);
    for (int k = 0; k < 4; k++) {
        const uint8_t bit = uint8_t(1 << k);
        size_t pres = 0, broke = 0, rd = 0, elig = 0, tailn = 0;
        uint64_t calls_elig = 0, sites_broke = 0;
        for (size_t i = 0; i < funcs.size(); i++) {
            if (!called[i]) continue;
            if (preserves[i] & bit) pres++; else { broke++; sites_broke += called[i]; }
            if (reads[i] & bit) rd++;
            if (tail_saved[i] & bit) tailn++;
            if ((preserves[i] & bit) && (saves[i] & bit) && !(reads[i] & bit) && !(tail_saved[i] & bit)) {
                elig++;
                calls_elig += calls_saved[i][k];
            }
        }
        std::fprintf(f, "%s, called functions: preserve %zu, do not %zu (%llu direct call sites), read the caller's value %zu, "
                     "jump out while saved %zu; eligible (save, preserve, no input, no saved tail) %zu with %llu calls "
                     "while saved\n", kCsrName[k], pres, broke, (unsigned long long)sites_broke, rd, tailn, elig,
                     (unsigned long long)calls_elig);
    }
    // the roots: functions that break the convention by their own instructions (not through a callee), with the
    // number of functions whose breaking traces back to them (following "call" causes)
    std::vector<uint32_t> blamed(funcs.size(), 0);
    for (size_t i = 0; i < funcs.size(); i++) {
        for (int k = 0; k < 4; k++) {
            if ((preserves[i] >> k) & 1) continue;
            size_t j = i;
            for (int hop = 0; hop < 64; hop++) {
                if ((root[j] >> k) & 1) { blamed[j]++; break; }
                const std::string& w = why[j];
                const std::string key = std::string("[") + kCsrName[k] + ": call ";
                const size_t p = w.find(key);
                if (p == std::string::npos) break;
                const uint32_t t = uint32_t(std::strtoul(w.c_str() + p + key.size(), nullptr, 16));
                auto it = index.find(t);
                if (it == index.end()) break;
                j = it->second;
            }
        }
    }
    std::fprintf(f, "-- roots (own instructions break a register; functions traced back to them; direct call sites)\n");
    std::vector<std::pair<uint32_t, size_t>> roots;
    for (size_t i = 0; i < funcs.size(); i++)
        if (root[i]) roots.push_back({blamed[i], i});
    std::sort(roots.rbegin(), roots.rend());
    for (size_t j = 0; j < roots.size() && j < 80; j++)
        std::fprintf(f, "  %08X  traced %6u  sites %5u  %s\n", funcs[roots[j].second], roots[j].first,
                     called[roots[j].second], why[roots[j].second].c_str());
    std::fprintf(f, "roots in all: %zu\n", roots.size());
    // every function's masks (bit 0 ebx, 1 esi, 2 edi, 3 ebp) for joining with a profile: an exception frame (writes
    // fs:[0] or calls the SEH / C++ EH prolog), callees that do not preserve or read a register
    if (FILE* c = std::fopen((path + ".csv").c_str(), "w")) {
        std::fprintf(c, "va,called,preserves,reads,saves,tail_saved,eh,callee_breaks,callee_reads,calls_ebx,calls_esi,calls_edi,calls_ebp,why\n");
        for (size_t i = 0; i < funcs.size(); i++) {
            std::fprintf(c, "%08X,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u,%u,%u,%s\n", funcs[i], called[i], preserves[i], reads[i],
                         saves[i], tail_saved[i], has_eh[i] ? 1 : 0, callee_breaks[i], callee_reads[i], calls_saved[i][0],
                         calls_saved[i][1], calls_saved[i][2], calls_saved[i][3], why[i].c_str());
        }
        std::fclose(c);
    }
    for (int k = 0; k < 4; k++) {
        const uint8_t bit = uint8_t(1 << k);
        std::fprintf(f, "-- %s: called functions that do not preserve it (call sites, why)\n", kCsrName[k]);
        std::vector<std::pair<uint32_t, size_t>> list;
        for (size_t i = 0; i < funcs.size(); i++)
            if (called[i] && !(preserves[i] & bit)) list.push_back({called[i], i});
        std::sort(list.rbegin(), list.rend());
        for (size_t j = 0; j < list.size() && j < 60; j++)
            std::fprintf(f, "  %08X  %5u  %s\n", funcs[list[j].second], list[j].first, why[list[j].second].c_str());
        std::fprintf(f, "-- %s: called functions that read the caller's value (call sites)\n", kCsrName[k]);
        list.clear();
        for (size_t i = 0; i < funcs.size(); i++)
            if (called[i] && (reads[i] & bit)) list.push_back({called[i], i});
        std::sort(list.rbegin(), list.rend());
        for (size_t j = 0; j < list.size() && j < 40; j++)
            std::fprintf(f, "  %08X  %5u\n", funcs[list[j].second], list[j].first);
    }
    std::fclose(f);
}
