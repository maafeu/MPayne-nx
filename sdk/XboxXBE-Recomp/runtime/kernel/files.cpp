#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <unordered_map>
#include <cerrno>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __SWITCH__
#include <switch.h>
#endif

#include "app/app.h"
#include "kernel/crypto.h"
#include "kernel/disc.h"
#include "kernel/kernel.h"
#include "kernel/exports.h"

namespace fs = std::filesystem;

namespace kernel {

// MPayne-nx: the first 200 misses, and the first 400 of sound files beyond them (a level's probes of loose folders use up
// the general count before its sounds load)
static void LogMissing(const std::string& name) {
    static std::atomic<uint32_t> all{0}, sounds{0};
    bool wav = name.size() > 4 && (name.compare(name.size() - 4, 4, ".wav") == 0 || name.compare(name.size() - 4, 4, ".WAV") == 0);
    if (all++ < 200 || (wav && sounds++ < 400)) LOGI("missing %s", name.c_str());
}
namespace {

std::mutex g_links_lock;
std::map<std::string, std::string> g_links;    // upper case "\??\D:" -> "\Device\CdRom0"
std::map<std::string, fs::path> g_devices;     // upper case device -> host directory
constexpr char kCdRom[] = "\\DEVICE\\CDROM0";

std::string Upper(std::string s) {
    for (char& c : s) c = char(std::toupper(uint8_t(c)));
    return s;
}

std::string Normalize(std::string p) {
    std::replace(p.begin(), p.end(), '/', '\\');
    std::string out;
    for (char c : p) {
        if (c == '\\' && !out.empty() && out.back() == '\\') continue;
        out += c;
    }
    while (out.size() > 1 && out.back() == '\\') out.pop_back();
    return out;
}

// MPayne-nx (2026-12-01): whether a host path exists and whether it is a folder, asked once. On the Switch stat()
// (behind fs::exists, fs::is_directory and fs::status) costs the card's file system about six requests for a file: its
// entry type, an open, its size, a close, its time stamp, and the time service's conversion of it (P9's chains under
// fsdev_stat). An open of a save file asked that three or four times (MatchCase's exists, then exists and
// is_directory): the checkpoint autosave's 170-290 ms frame was mostly such requests. The entry type alone is one
// request (fsFsGetEntryType) and answers both questions. A path it cannot answer (another error, a "." part or a name
// starting with a dot) goes through fs::status, as everywhere else.
enum class HostKind { None, File, Dir };
HostKind HostKindOf(const fs::path& p) {
#ifdef __SWITCH__
    const std::string s = p.string();
    if (s.find("/.") == std::string::npos && s.find("\\") == std::string::npos) {
        FsFileSystem* dev = nullptr;
        char path[FS_MAX_PATH] = {};
        if (fsdevTranslatePath(s.c_str(), &dev, path) != -1 && dev) {
            FsDirEntryType t;
            const Result rc = fsFsGetEntryType(dev, path, &t);
            if (R_SUCCEEDED(rc)) return t == FsDirEntryType_Dir ? HostKind::Dir : HostKind::File;
            if (R_VALUE(rc) == 0x202) return HostKind::None;  // fs (module 2), description 1: no such path (ENOENT)
        }
    }
#endif
    std::error_code ec;
    const fs::file_status st = fs::status(p, ec);
    return fs::is_directory(st) ? HostKind::Dir : fs::exists(st) ? HostKind::File : HostKind::None;
}

// host lookup that ignores case on file systems that do not
fs::path MatchCase(const fs::path& dir, const std::vector<std::string>& parts) {
    fs::path cur = dir;
    for (auto& part : parts) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            cur = cur.parent_path();
            continue;
        }
        fs::path direct = cur / part;
        std::error_code ec;
        if (HostKindOf(direct) != HostKind::None) {
            cur = direct;
            continue;
        }
        bool found = false;
        std::string want = Upper(part);
        for (auto& e : fs::directory_iterator(cur, ec)) {
            if (Upper(e.path().filename().string()) == want) {
                cur = e.path();
                found = true;
                break;
            }
        }
        if (!found) cur = direct;
    }
    return cur;
}

struct File : Object {
    fs::path host;
    std::string xbox;
    FILE* fp = nullptr;
    // MPayne-nx (2026-11-29): where fp stands after a read (Transfer), so a read that goes on from there needs no seek
    // and keeps the stream's buffer; UINT64_MAX after a write or when not known (a seek always comes between a write
    // and a read on the same stream)
    uint64_t read_at = UINT64_MAX;
    // MPayne-nx (2026-12-01): the same for writes: where fp stands after a write, so a write that goes on from there
    // needs no seek. A seek flushes the stream, so each of the autosave's small writes in a row (SaveImage.xbx: eight
    // writes from 4 to 2,048 bytes) went to the card as a request of its own; now they gather in the stream's buffer
    // until it fills, a seek elsewhere, a size query, a cut, a flush or the close. UINT64_MAX after a read or when not
    // known
    uint64_t write_at = UINT64_MAX;
    const Disc::Entry* entry = nullptr;  // on the disc image instead of a host path
    bool dir = false;
    uint64_t pos = 0;
    // FILE_SYNCHRONOUS_IO_ALERT/NONALERT: only such a handle keeps a current byte offset that transfers move,
    // an overlapped one reads at the offset it passes and XAPI then moves the pointer itself with SetFilePointer
    bool sync_io = true;
    std::vector<fs::directory_entry> entries;
    std::vector<const Disc::Entry*> disc_entries;
    size_t next = 0;
    bool listed = false;
    bool delete_on_close = false;
    bool wrote = false;  // MPayne-nx (2026-12-02, a54): written through this handle (app::SaveWritten at the close)
    // MPayne-nx (2026-11-30): the whole file, read at open for a read-only handle the title streams from
    // (SetInMemoryFilter, kernel.h); its reads are served from here. fp stays open for the size and the rest
    std::shared_ptr<const std::vector<uint8_t>> mem;
    std::mutex io;  // threads sharing a handle: seek and transfer stay together
    File() : Object(ObjType::File) {}
    ~File() override {
        if (fp) std::fclose(fp);
        if (delete_on_close) {
            std::error_code ec;
            fs::remove(host, ec);
        }
        // MPayne-nx (2026-12-02, series a54): a file the title wrote on its save drive, closed: a save, a long frame
        // already (CloseHandle lets the object go outside its lock)
        if (wrote && xbox.size() > 2 && (xbox[0] == 'U' || xbox[0] == 'u') && xbox[1] == ':') app::SaveWritten();
    }
};

struct Link : Object {
    std::string target;
    Link() : Object(ObjType::SymLink) {}
};

uint64_t ToFileTime(fs::file_time_type t) {
    using namespace std::chrono;
    auto sys = time_point_cast<nanoseconds>(t - fs::file_time_type::clock::now() + system_clock::now());
    return uint64_t(sys.time_since_epoch().count() / 100 + 116444736000000000ll);
}

#ifdef __SWITCH__
// The card's file system will not open a file a second time while a handle to it can write, and stat (and
// libstdc++'s file_size) opens it: a file the title holds open is asked through its own handle (fstat)
static uint64_t OpenSize(FILE* fp, std::error_code& ec) {
    struct stat st;
    if (::fstat(fileno(fp), &st)) {
        ec = std::error_code(errno, std::generic_category());
        return uint64_t(-1);
    }
    ec.clear();
    return uint64_t(st.st_size);
}
static uint64_t HostSize(const fs::path& p, std::error_code& ec) {
    struct stat st;
    if (::stat(p.c_str(), &st)) {
        ec = std::error_code(errno, std::generic_category());
        return uint64_t(-1);
    }
    ec.clear();
    return uint64_t(st.st_size);
}

static uint64_t HostTime(const fs::path& p) {
    struct stat st;
    if (::stat(p.c_str(), &st)) return 116444736000000000ull;
    return uint64_t(st.st_mtime) * 10000000ull + 116444736000000000ull;
}
#else
static uint64_t HostSize(const fs::path& p, std::error_code& ec) { return fs::file_size(p, ec); }

static uint64_t HostTime(const fs::path& p) {
    std::error_code ec;
    return ToFileTime(fs::last_write_time(p, ec));
}
#endif

void FillNetworkInfo(uint32_t out, uint64_t t, uint64_t size, bool dir) {
    for (int i = 0; i < 4; i++) W64(out + i * 8, t);
    W64(out + 0x20, (size + 0xFFF) & ~0xFFFull);
    W64(out + 0x28, size);
    W32(out + 0x30, dir ? 0x10 : 0x80);  // FILE_ATTRIBUTE_DIRECTORY or NORMAL
}

void FillNetworkInfo(uint32_t out, const fs::path& p) {
#ifdef __SWITCH__
    // MPayne-nx (2026-12-01): one stat for the three answers below (each stat is about six requests to the card)
    struct stat st;
    if (::stat(p.c_str(), &st) == 0) {
        const bool d = S_ISDIR(st.st_mode);
        FillNetworkInfo(out, uint64_t(st.st_mtime) * 10000000ull + 116444736000000000ull, d ? 0 : uint64_t(st.st_size), d);
        return;
    }
#endif
    std::error_code ec;
    bool dir = fs::is_directory(p, ec);
    FillNetworkInfo(out, HostTime(p), dir ? 0 : HostSize(p, ec), dir);
}

void FillNetworkInfo(uint32_t out, const Disc::Entry& e) {
    FillNetworkInfo(out, MountedDisc()->Time(), e.dir ? 0 : e.size, e.dir);
}

// MPayne-nx (2026-11-28): the game's own folder (D:, the console's DVD) does not change while the game runs, yet each
// query there cost the card's file system several requests per path step (MatchCase's exists for each part, then
// exists, is_directory and two stats; about 0.7 % of the game thread in play on the console). Its path resolutions
// and attributes are kept: the same answers, asked once. Anything that creates, deletes or renames under it forgets
// them all. The B halves of an in-run A/B with ab_target "files" ask every time, as before.
struct HostInfo {
    bool exists = false, dir = false;
    uint64_t size = uint64_t(-1);          // HostSize's, -1 when it fails
    uint64_t time = 116444736000000000ull;  // HostTime's
};
std::mutex g_cd_lock;
std::string g_cd_root;                                      // the D: folder's host path, set by MountDefaults
std::unordered_map<std::string, std::string> g_cd_resolve;  // upper case parts below D: -> host path
std::unordered_map<std::string, HostInfo> g_cd_info;        // host path below D: -> its attributes

bool CdCacheOn() {
    const app::Settings& s = app::Get();
    return !(s.ab_seconds && s.ab_target == "files" && app::AbB());
}

bool UnderCd(const std::string& host) {
    return !g_cd_root.empty() && host.size() > g_cd_root.size() && host.compare(0, g_cd_root.size(), g_cd_root) == 0 &&
           (host[g_cd_root.size()] == '/' || host[g_cd_root.size()] == '\\');
}

HostInfo Probe(const fs::path& p) {
    HostInfo i;
    std::error_code ec;
    const HostKind k = HostKindOf(p);  // MPayne-nx (2026-12-01)
    i.exists = k != HostKind::None;
    if (!i.exists) return i;
    i.dir = k == HostKind::Dir;
    i.time = HostTime(p);
    i.size = HostSize(p, ec);
    return i;
}

// the attributes of a host path, kept below D:
HostInfo Info(const std::string& host) {
    if (!UnderCd(host) || !CdCacheOn()) return Probe(host);
    {
        std::lock_guard<std::mutex> lock(g_cd_lock);
        auto it = g_cd_info.find(host);
        if (it != g_cd_info.end()) return it->second;
    }
    HostInfo i = Probe(host);
    std::lock_guard<std::mutex> lock(g_cd_lock);
    g_cd_info.emplace(host, i);
    return i;
}

// a change below D: (create, delete, rename): what was kept may be wrong now
void ForgetCd(const std::string& host) {
    if (!UnderCd(host)) return;
    std::lock_guard<std::mutex> lock(g_cd_lock);
    g_cd_resolve.clear();
    g_cd_info.clear();
}

void FillNetworkInfo(uint32_t out, const HostInfo& i) { FillNetworkInfo(out, i.time, i.dir ? 0 : i.size, i.dir); }

bool WildMatch(const std::string& pat, const std::string& s) {
    size_t p = 0, i = 0, star = std::string::npos, mark = 0;
    while (i < s.size()) {
        if (p < pat.size() && (pat[p] == '?' || std::toupper(uint8_t(pat[p])) == std::toupper(uint8_t(s[i])))) {
            p++;
            i++;
        } else if (p < pat.size() && pat[p] == '*') {
            star = p++;
            mark = i;
        } else if (star != std::string::npos) {
            p = star + 1;
            i = ++mark;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') p++;
    return p == pat.size();
}

// past 2 GB a long offset wraps on Windows
void Seek(FILE* fp, uint64_t pos) {
#ifdef _WIN32
    _fseeki64(fp, int64_t(pos), SEEK_SET);
#else
    fseeko(fp, off_t(pos), SEEK_SET);
#endif
}

// MPayne-nx (2026-11-29): a read-only file's stdio buffer on the Switch at 32 KB (before its first transfer). In
// Docks B-1 the title's thread spent 0.6 % in svcSendSyncRequest under fsFileRead, from __srefill: the streamed
// ambience (docks_loading_area.wav) is read 9,216 bytes at a time, about three times a second, and each read was
// filled from the card one stream buffer at a time (the size is logged at the first reads, Transfer). Reads that go on
// where the last ended no longer seek either, so the buffer serves them. The bytes read are the same.
// (2026-12-01) Writable files too (newlib gives them 1 KB): with writes in a row no longer seeking (File::write_at),
// a save's small writes gather into one request. The bytes written are the same.
static void ReadBuffer(FILE* fp) {
#ifdef __SWITCH__
    std::setvbuf(fp, nullptr, _IOFBF, 32 * 1024);
#else
    (void)fp;
#endif
}

// MPayne-nx (2026-11-30), SetInMemoryFilter (kernel.h): the files kept whole in memory, by host path, shared by the
// handles that have them open (a copy lives as long as one of them)
std::function<bool(const std::string&)> g_mem_filter;
std::mutex g_mem_lock;
std::unordered_map<std::string, std::weak_ptr<const std::vector<uint8_t>>> g_mem_files;
uint64_t g_mem_loaded = 0, g_mem_bytes = 0, g_mem_shared = 0;  // under g_mem_lock
double g_mem_ms = 0;
std::atomic<uint64_t> g_mem_reads{0}, g_mem_checked{0}, g_mem_differ{0};

bool MemVerify() {
    static const bool on = [] {
        const char* e = std::getenv("XBE_MEM_VERIFY");
        return e && std::string(e) != "0";
    }();
    return on;
}

// the file is about to change (opened to write, deleted, renamed, cut): a later open reads it again
void ForgetInMemory(const std::string& host) {
    if (!g_mem_filter || host.empty()) return;
    std::lock_guard<std::mutex> lock(g_mem_lock);
    g_mem_files.erase(host);
}

// a read-only handle just opened on a host file: the whole file read into memory when the filter takes its Xbox path
// (or the copy another handle holds shared); anything that fails leaves the handle reading the card as before
void LoadInMemory(File& f) {
    if (!g_mem_filter || !f.fp || f.dir || !g_mem_filter(f.xbox)) return;
    const std::string key = f.host.string();
    std::lock_guard<std::mutex> lock(g_mem_lock);
    if (auto it = g_mem_files.find(key); it != g_mem_files.end())
        if (auto m = it->second.lock()) {
            f.mem = std::move(m);
            g_mem_shared++;
            return;
        }
    const auto t0 = std::chrono::steady_clock::now();
    std::error_code ec;
#ifdef __SWITCH__
    const uint64_t size = OpenSize(f.fp, ec);
#else
    const uint64_t size = HostSize(f.host, ec);
#endif
    if (ec || size > (32u << 20)) return;
    auto buf = std::make_shared<std::vector<uint8_t>>(size_t(size));
    Seek(f.fp, 0);
    const size_t got = size ? std::fread(buf->data(), 1, size_t(size), f.fp) : 0;
    f.read_at = UINT64_MAX;  // the stream has moved: a read through it seeks first
    f.write_at = UINT64_MAX;
    if (got != size) {
        std::clearerr(f.fp);
        LOG_FIRST(8, "files: %s not kept in memory: %zu of %llu bytes read", f.xbox.c_str(), got,
                  (unsigned long long)size);
        return;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    g_mem_files[key] = buf;
    f.mem = std::move(buf);
    g_mem_loaded++;
    g_mem_bytes += size;
    g_mem_ms += ms;
    LOG_FIRST(12, "files: %s kept in memory (%llu KB, %.1f ms)", f.xbox.c_str(), (unsigned long long)(size >> 10), ms);
    if (g_mem_loaded % 25 == 0)
        LOGI("files: %llu files read into memory so far, %.1f MB in %.0f ms (%llu opens shared a kept copy)",
             (unsigned long long)g_mem_loaded, double(g_mem_bytes) / 1048576.0, g_mem_ms,
             (unsigned long long)g_mem_shared);
}

void IoStatus(uint32_t iosb, uint32_t status, uint32_t info) {
    if (!iosb) return;
    W32(iosb, status);
    W32(iosb + 4, info);
}

std::shared_ptr<File> FileFromHandle(uint32_t h) {
    ObjectRef o = FromHandle(h);
    if (!o || o->type != ObjType::File) return nullptr;
    return std::static_pointer_cast<File>(o);
}

std::string ObjectName(uint32_t attrs, uint32_t* root = nullptr) {
    if (root) *root = R32(attrs);
    return ReadAnsiString(R32(attrs + 4));
}

void Complete(uint32_t event, uint32_t apc, uint32_t apc_ctx, uint32_t iosb) {
    if (event)
        if (ObjectRef e = FromHandle(event)) SetEvent(*e);
    if (apc && Current()) QueueApc(*Current(), apc, apc_ctx, iosb, 0);
}

}  // namespace

std::string ReadAnsiString(uint32_t str) {
    if (!str) return {};
    uint16_t len = R16(str);
    uint32_t buf = R32(str + 4);
    if (!buf) return {};
    return std::string(reinterpret_cast<const char*>(HostPtr(buf)), len);
}

std::string ReadCString(uint32_t va, size_t max) {
    std::string s;
    if (!va) return s;
    for (size_t i = 0; i < max; i++) {
        char c = char(G<uint8_t>(va + uint32_t(i)));
        if (!c) break;
        s += c;
    }
    return s;
}

void MountDefaults(const std::string& game_dir, const std::string& data_dir) {
    std::lock_guard<std::mutex> lock(g_links_lock);
    fs::path d = data_dir;
    g_devices[kCdRom] = game_dir;
    {
        std::lock_guard<std::mutex> cd(g_cd_lock);
        g_cd_root = fs::path(game_dir).string();
        while (g_cd_root.size() > 1 && (g_cd_root.back() == '/' || g_cd_root.back() == '\\')) g_cd_root.pop_back();
        g_cd_resolve.clear();
        g_cd_info.clear();
    }
    g_devices["\\DEVICE\\HARDDISK0\\PARTITION1"] = d / "E";
    g_devices["\\DEVICE\\HARDDISK0\\PARTITION2"] = d / "C";
    g_devices["\\DEVICE\\HARDDISK0\\PARTITION3"] = d / "X";
    g_devices["\\DEVICE\\HARDDISK0\\PARTITION4"] = d / "Y";
    g_devices["\\DEVICE\\HARDDISK0\\PARTITION5"] = d / "Z";
    for (auto& [k, v] : g_devices) {
        std::error_code ec;
        fs::create_directories(v, ec);
    }
    g_links["\\??\\D:"] = "\\Device\\CdRom0";
    const Disc* disc = MountedDisc();
    LOGI("files: D: is %s, hard disk under %s", disc ? disc->Path().string().c_str() : game_dir.c_str(), data_dir.c_str());
}

bool CreateSymbolicLink(const std::string& link, const std::string& target) {
    std::lock_guard<std::mutex> lock(g_links_lock);
    g_links[Upper(Normalize(link))] = Normalize(target);
    LOGI("files: link %s -> %s", link.c_str(), target.c_str());
    return true;
}

bool DeleteSymbolicLink(const std::string& link) {
    std::lock_guard<std::mutex> lock(g_links_lock);
    return g_links.erase(Upper(Normalize(link))) != 0;
}

std::string QuerySymbolicLink(const std::string& link) {
    std::lock_guard<std::mutex> lock(g_links_lock);
    auto it = g_links.find(Upper(Normalize(link)));
    return it == g_links.end() ? std::string() : it->second;
}

namespace {

struct Target {
    std::string host;                    // empty on the disc image or unmapped
    bool disc = false;                   // on the mounted disc image
    const Disc::Entry* entry = nullptr;  // there: the file or folder, null when missing
};

Target Resolve(const std::string& xbox_path, uint32_t root_handle) {
    std::string p = Normalize(xbox_path);
    if (root_handle) {
        if (auto f = FileFromHandle(root_handle)) p = Normalize(f->xbox + "\\" + p);
    }
    if (p.size() >= 2 && p[1] == ':') p = "\\??\\" + p;
    std::lock_guard<std::mutex> lock(g_links_lock);
    for (int depth = 0; depth < 8; depth++) {
        std::string up = Upper(p);
        bool changed = false;
        for (auto& [k, v] : g_links) {
            if (up.compare(0, k.size(), k) == 0 && (up.size() == k.size() || up[k.size()] == '\\')) {
                p = v + p.substr(k.size());
                changed = true;
                break;
            }
        }
        if (!changed) break;
    }
    std::string up = Upper(p);
    const std::pair<const std::string, fs::path>* best = nullptr;
    for (auto& e : g_devices)
        if (up.compare(0, e.first.size(), e.first) == 0 && (up.size() == e.first.size() || up[e.first.size()] == '\\'))
            if (!best || e.first.size() > best->first.size()) best = &e;
    if (!best) return {};
    std::vector<std::string> parts;
    std::string rest = p.substr(best->first.size());
    size_t s = 0;
    while (s < rest.size()) {
        size_t e = rest.find('\\', s);
        if (e == std::string::npos) e = rest.size();
        if (e > s) parts.push_back(rest.substr(s, e - s));
        s = e + 1;
    }
    // no Xbox name holds ':', and fs::path would take "D:" as a host drive
    for (auto& part : parts)
        if (part.find(':') != std::string::npos) return {};
    if (best->first == kCdRom)
        if (const Disc* disc = MountedDisc()) return {{}, true, disc->Find(parts)};
    // MPayne-nx: below D:, the resolution kept (Info); "." and ".." never are
    if (best->first == kCdRom && CdCacheOn()) {
        std::string key;
        bool plain = true;
        for (auto& part : parts) {
            if (part == "." || part == "..") plain = false;
            key += Upper(part);
            key += '\\';
        }
        if (plain) {
            {
                std::lock_guard<std::mutex> cd(g_cd_lock);
                auto it = g_cd_resolve.find(key);
                if (it != g_cd_resolve.end()) return {it->second};
            }
            std::string host = MatchCase(best->second, parts).string();
            std::lock_guard<std::mutex> cd(g_cd_lock);
            g_cd_resolve.emplace(std::move(key), host);
            return {host};
        }
    }
    return {MatchCase(best->second, parts).string()};
}

// the disc image is read only: nothing on it is created, replaced or written
uint32_t OpenOnDisc(const Disc::Entry* e, const std::string& name, uint32_t handle_out, uint32_t iosb, uint32_t disposition,
                    uint32_t options) {
    if (!e && (disposition == 1 || disposition == 4)) {  // FILE_OPEN or FILE_OVERWRITE need an existing file
        LogMissing(name);
        IoStatus(iosb, kObjectNameNotFound, 5);
        return kObjectNameNotFound;
    }
    if (!e || (disposition != 1 && disposition != 3)) {
        IoStatus(iosb, kAccessDenied, 0);
        return kAccessDenied;
    }
    if (e->dir && !(options & 1) && (options & 0x40)) {  // options 1 FILE_DIRECTORY_FILE, 0x40 FILE_NON_DIRECTORY_FILE
        IoStatus(iosb, kFileIsADirectory, 0);
        return kFileIsADirectory;
    }
    auto f = std::make_shared<File>();
    f->xbox = Normalize(name);
    f->entry = e;
    f->dir = e->dir;
    f->sync_io = options & 0x30;
    W32(handle_out, NewHandle(f));
    IoStatus(iosb, kSuccess, 1);
    LOG_FIRST(400, "open %s", name.c_str());
    return kSuccess;
}

}  // namespace

std::string ResolvePath(const std::string& xbox_path, uint32_t root_handle) { return Resolve(xbox_path, root_handle).host; }

// MPayne-nx (2026-11-30), kernel.h: set once, before the boot
void SetInMemoryFilter(std::function<bool(const std::string& xbox_path)> filter) {
    std::lock_guard<std::mutex> lock(g_mem_lock);
    g_mem_filter = std::move(filter);
    LOGI("files: the title's streamed files are read whole into memory at open%s",
         MemVerify() ? " (XBE_MEM_VERIFY: every read compared with the file)" : "");
}

bool ReadGameFile(const std::string& xbox_path, std::vector<uint8_t>& out) {
    Target t = Resolve(xbox_path, 0);
    if (t.disc) {
        if (!t.entry || t.entry->dir) return false;
        out.resize(t.entry->size);
        return MountedDisc()->Read(*t.entry, 0, out.data(), t.entry->size) == t.entry->size;
    }
    std::ifstream f(t.host, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

// exports

KERNEL_EXPORT(190, NtCreateFile, 9) {
    uint32_t handle_out = a[0], access = a[1], attrs = a[2], iosb = a[3], disposition = a[7], options = a[8];
    (void)access;
    uint32_t root;
    std::string name = ObjectName(attrs, &root);
    Target t = Resolve(name, root);
    if (t.disc) return OpenOnDisc(t.entry, name, handle_out, iosb, disposition, options);
    const std::string& host = t.host;
    if (host.empty()) {
        LOGW("NtCreateFile: no mapping for %s", name.c_str());
        IoStatus(iosb, kObjectPathNotFound, 0);
        return kObjectPathNotFound;
    }
    std::error_code ec;
    // MPayne-nx: an open of an existing file asks the kept attributes (Info); anything else may change D: (ForgetCd)
    bool exists, is_dir;
    if (disposition == 1 && UnderCd(host) && CdCacheOn()) {
        const HostInfo i = Info(host);
        exists = i.exists;
        is_dir = i.exists && i.dir;
    } else {
        if (disposition != 1) ForgetCd(host);
        const HostKind k = HostKindOf(host);  // MPayne-nx (2026-12-01): one request on the Switch
        exists = k != HostKind::None;
        is_dir = k == HostKind::Dir;
    }
    bool want_dir = options & 1;
    uint32_t info = 1;  // FILE_OPENED
    if (want_dir || is_dir) {
        if (!exists) {
            if (disposition == 1 || disposition == 4) {
                IoStatus(iosb, kObjectNameNotFound, 5);
                return kObjectNameNotFound;
            }
            fs::create_directories(host, ec);
            info = 2;
        } else if (disposition == 2) {
            IoStatus(iosb, kObjectNameCollision, 4);
            return kObjectNameCollision;
        }
        if (!want_dir && (options & 0x40)) {
            IoStatus(iosb, kFileIsADirectory, 0);
            return kFileIsADirectory;
        }
        auto f = std::make_shared<File>();
        f->host = host;
        f->xbox = Normalize(name);
        f->dir = true;
        W32(handle_out, NewHandle(f));
        IoStatus(iosb, kSuccess, info);
        return kSuccess;
    }
    const char* mode = nullptr;
    switch (disposition) {
        case 0:  // supersede
        case 5:  // overwrite if
            mode = "w+b";
            info = exists ? 3 : 2;
            break;
        case 1:  // open
            if (!exists) {
                LogMissing(name);
                IoStatus(iosb, kObjectNameNotFound, 5);
                return kObjectNameNotFound;
            }
            mode = "r+b";
            break;
        case 2:  // create
            if (exists) {
                IoStatus(iosb, kObjectNameCollision, 4);
                return kObjectNameCollision;
            }
            mode = "w+b";
            info = 2;
            break;
        case 3:  // open if
            mode = exists ? "r+b" : "w+b";
            info = exists ? 1 : 2;
            break;
        case 4:  // overwrite
            if (!exists) {
                IoStatus(iosb, kObjectNameNotFound, 5);
                return kObjectNameNotFound;
            }
            mode = "w+b";
            info = 3;
            break;
        default:
            return kInvalidParameter;
    }
    // a file in a missing folder fails as on the console: XAPI probes saves with OPEN_ALWAYS
    if (!exists && HostKindOf(fs::path(host).parent_path()) != HostKind::Dir) {
        IoStatus(iosb, kObjectPathNotFound, 0);
        return kObjectPathNotFound;
    }
#ifdef __SWITCH__
    // a handle that can write locks the file on the card against any other open: one that only reads stays "rb"
    // (GENERIC_WRITE, GENERIC_ALL, MAXIMUM_ALLOWED, WRITE_DAC/OWNER, DELETE, FILE_WRITE_DATA/APPEND/EA/ATTRIBUTES)
    if (std::string(mode) == "r+b" && !(access & 0x520D0116u)) mode = "rb";
#endif
    // MPayne-nx (2026-11-30): an existing file opened without truncation by a handle that asks no write access (the
    // mask above) may be kept in memory (SetInMemoryFilter); any other open may change it. By the access asked, so the
    // PC (which opens such files "r+b") takes the same path as the Switch
    const bool keepable = (std::string(mode) == "rb" || std::string(mode) == "r+b") && !(access & 0x520D0116u);
    if (!keepable) {
        ForgetInMemory(host);
        // a diagnostic: an open that only opens (not the game's copies to Z:, which create the file write-only)
        if (g_mem_filter && (disposition == 1 || disposition == 3) && g_mem_filter(Normalize(name)))
            LOG_FIRST(16, "files: %s not kept in memory: access %08X, disposition %u, mode %s", name.c_str(), access,
                      disposition, mode);
    }
    FILE* fp = std::fopen(host.c_str(), mode);
    if (!fp && std::string(mode) == "r+b") fp = std::fopen(host.c_str(), "rb");  // read only media
    if (!fp) {
        LOGW("NtCreateFile: cannot open %s", host.c_str());
        IoStatus(iosb, kAccessDenied, 0);
        return kAccessDenied;
    }
    ReadBuffer(fp);  // MPayne-nx (2026-12-01): writable files as well
    auto f = std::make_shared<File>();
    f->host = host;
    f->xbox = Normalize(name);
    f->fp = fp;
    f->delete_on_close = options & 0x1000;  // FILE_DELETE_ON_CLOSE
    f->sync_io = options & 0x30;
    // MPayne-nx (2026-11-30): a file the title streams from, whole into memory (SetInMemoryFilter)
    if (f->delete_on_close) ForgetInMemory(host);
    else if (keepable) LoadInMemory(*f);
    W32(handle_out, NewHandle(f));
    IoStatus(iosb, kSuccess, info);
    LOG_FIRST(400, "open %s", name.c_str());
    return kSuccess;
}

KERNEL_EXPORT(202, NtOpenFile, 6) {
    // same as create with FILE_OPEN
    uint32_t handle_out = a[0], attrs = a[2], iosb = a[3], options = a[5];
    uint32_t root;
    std::string name = ObjectName(attrs, &root);
    Target t = Resolve(name, root);
    if (t.disc) return OpenOnDisc(t.entry, name, handle_out, iosb, 1, options);
    const std::string& host = t.host;
    // MPayne-nx: below D:, the kept attributes (Info)
    const bool kept = !host.empty() && UnderCd(host) && CdCacheOn();
    // MPayne-nx (2026-12-01): one probe for both questions (HostKindOf)
    HostInfo i = kept ? Info(host) : HostInfo{};
    if (!kept && !host.empty()) {
        const HostKind k = HostKindOf(host);
        i.exists = k != HostKind::None;
        i.dir = k == HostKind::Dir;
    }
    if (host.empty() || !i.exists) {
        LogMissing(name);
        IoStatus(iosb, kObjectNameNotFound, 5);
        return host.empty() ? kObjectPathNotFound : kObjectNameNotFound;
    }
    auto f = std::make_shared<File>();
    f->host = host;
    f->xbox = Normalize(name);
    f->dir = i.dir;
    if (!f->dir) {
#ifdef __SWITCH__
        // as in NtCreateFile: only a handle that writes may lock the file on the card
        if (a[1] & 0x520D0116u) f->fp = std::fopen(host.c_str(), "r+b");
#else
        f->fp = std::fopen(host.c_str(), "r+b");
#endif
        if (!f->fp) f->fp = std::fopen(host.c_str(), "rb");
        if (f->fp) ReadBuffer(f->fp);  // MPayne-nx (2026-12-01): writable files as well
        if (!f->fp) return kAccessDenied;
        // MPayne-nx (2026-11-30): by the access asked, as in NtCreateFile (SetInMemoryFilter)
        if (a[1] & 0x520D0116u) {
            ForgetInMemory(host);
            if (g_mem_filter && g_mem_filter(f->xbox))
                LOG_FIRST(16, "files: %s not kept in memory (NtOpenFile): access %08X", f->xbox.c_str(), a[1]);
        } else {
            LoadInMemory(*f);
        }
    }
    f->sync_io = options & 0x30;
    W32(handle_out, NewHandle(f));
    IoStatus(iosb, kSuccess, 1);
    return kSuccess;
}

// I/O completes before the call returns: the status block is written, then the file object, the event and the
// APC are signalled (GetOverlappedResult without an event waits on the file handle)
static uint32_t Finish(File& f, uint32_t status, uint32_t n, uint32_t event, uint32_t apc, uint32_t apc_ctx, uint32_t iosb) {
    IoStatus(iosb, status, n);
    SetEvent(f);
    Complete(event, apc, apc_ctx, iosb);
    return status;
}


static uint64_t Offset(File& f, uint32_t off) {
    int64_t o = off ? int64_t(R64(off)) : -1;
    return o >= 0 ? uint64_t(o) : f.pos;
}

// pages is the FILE_SEGMENT_ELEMENT array for scatter and gather, 0 for one buffer
static uint32_t Transfer(const Args& a, bool write, uint32_t pages) {
    uint32_t h = a[0], event = a[1], apc = a[2], apc_ctx = a[3], iosb = a[4], buf = a[5], len = a[6], off = a[7];
    auto f = FileFromHandle(h);
    if (!f || (!f->fp && !f->entry)) return kInvalidHandle;
    if (write && f->entry) return kAccessDenied;
    ResetEvent(*f);
    std::lock_guard<std::mutex> lock(f->io);
    // MP2-nx: a transfer over 8 ms is logged (the first 60, then every 100th; the log line names the thread): the
    // console's once-a-second long frames, to tell a synchronous SD read on the title's thread from the rest
    struct SlowLog {
        const File& f;
        uint32_t len;
        bool write;
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~SlowLog() {
            static std::atomic<uint32_t> count{0};
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (ms < 8.0) return;
            uint32_t c = count++;
            if (c < 60 || c % 100 == 0)
                LOGI("files: slow %s, %u bytes in %.1f ms: %s", write ? "write" : "read", len, ms, f.xbox.c_str());
        }
    } slow{*f, len, write};
    uint64_t pos = Offset(*f, off);
    // MPayne-nx (2026-11-30): a file kept in memory (LoadInMemory) is read from there, chunk by chunk as below
    if (!write && f->mem) {
        const std::vector<uint8_t>& m = *f->mem;
        uint32_t n = 0;
        while (n < len) {
            const uint32_t at = pages ? R32(pages + n / 0x1000 * 8) + n % 0x1000 : buf + n;
            const uint32_t chunk = pages ? std::min(len - n, 0x1000 - n % 0x1000) : len - n;
            const uint64_t p = pos + n;
            if (p >= m.size()) break;
            const uint32_t c = uint32_t(std::min<uint64_t>(chunk, m.size() - p));
            std::memcpy(HostPtr(at), m.data() + p, c);
            n += c;
            if (c < chunk) break;
        }
        // XBE_MEM_VERIFY=1 (a test aid): the same bytes read from the file and compared with what was handed over
        if (MemVerify() && f->fp && n) {
            std::vector<uint8_t> disk(n);
            Seek(f->fp, pos);
            const size_t got = std::fread(disk.data(), 1, n, f->fp);
            f->read_at = UINT64_MAX;
            f->write_at = UINT64_MAX;
            bool same = got == n;
            for (uint32_t k = 0; same && k < n;) {
                const uint32_t at = pages ? R32(pages + k / 0x1000 * 8) + k % 0x1000 : buf + k;
                const uint32_t c = pages ? std::min(n - k, 0x1000 - k % 0x1000) : n - k;
                same = std::memcmp(HostPtr(at), disk.data() + k, c) == 0;
                k += c;
            }
            g_mem_checked++;
            if (!same && g_mem_differ++ < 8) LOGW("files: %s read from memory at %llu differs from the file", f->xbox.c_str(),
                                                  (unsigned long long)pos);
        }
        // MP_FILE_TRACE (below) for reads served here too
        static const std::string mem_trace = [] {
            const char* t = std::getenv("MP_FILE_TRACE");
            return std::string(t ? t : "");
        }();
        if (!mem_trace.empty() && f->xbox.find(mem_trace) != std::string::npos)
            LOGI("files: read %s at %llu %u bytes -> %u (from memory)", f->xbox.c_str(), (unsigned long long)pos, len, n);
        const uint64_t reads = ++g_mem_reads;
        if (reads % 500 == 0)
            LOGI("files: %llu reads served from memory; verify: %llu compared, %llu differ", (unsigned long long)reads,
                 (unsigned long long)g_mem_checked.load(), (unsigned long long)g_mem_differ.load());
        if (f->sync_io || !off || int64_t(R64(off)) < 0) f->pos = pos + n;
        if (len && !n) return Finish(*f, kEndOfFile, 0, event, apc, apc_ctx, iosb);
        return Finish(*f, kSuccess, n, event, apc, apc_ctx, iosb);
    }
    // a read that goes on where the last read ended keeps the stream and its buffer (no seek; ReadBuffer), and so does
    // a write that goes on where the last write ended (MPayne-nx, 2026-12-01: File::write_at). Between a read and a
    // write the stream always seeks, as C asks
    if (f->fp && (write ? f->write_at != pos : f->read_at != pos)) Seek(f->fp, pos);
    uint32_t n = 0;
    while (n < len) {
        uint32_t at = pages ? R32(pages + n / 0x1000 * 8) + n % 0x1000 : buf + n;
        uint32_t chunk = pages ? std::min(len - n, 0x1000 - n % 0x1000) : len - n;
        // MPayne-nx (2026-11-28) diagnostic (the console's saves fail their signature): each block written to a save's
        // SaveData, its file offset, guest address and CRC-32, against the CRCs XcSHAUpdate logs for what was signed
        if (write && f->xbox.find("SaveData") != std::string::npos)
            LOG_FIRST(400, "files: write %s at %llu from %08X+%X crc %08X", f->xbox.c_str(), (unsigned long long)(pos + n),
                      at, chunk, crypto::Crc32(static_cast<const uint8_t*>(HostPtr(at)), chunk));
#ifdef __SWITCH__
        // guest memory is code memory here, which the file system's IPC refuses as a buffer: through the heap
        static thread_local std::vector<uint8_t> bounce;
        chunk = std::min<uint32_t>(chunk, 1u << 20);
        bounce.resize(chunk);
        if (write) std::memcpy(bounce.data(), HostPtr(at), chunk);
        size_t done = f->entry ? MountedDisc()->Read(*f->entry, pos + n, bounce.data(), chunk)
                      : write  ? std::fwrite(bounce.data(), 1, chunk, f->fp)
                               : std::fread(bounce.data(), 1, chunk, f->fp);
        if (!write) std::memcpy(HostPtr(at), bounce.data(), done);
#else
        size_t done = f->entry ? MountedDisc()->Read(*f->entry, pos + n, HostPtr(at), chunk)
                      : write  ? std::fwrite(HostPtr(at), 1, chunk, f->fp)
                               : std::fread(HostPtr(at), 1, chunk, f->fp);
#endif
        n += uint32_t(done);
        if (done < chunk) break;
    }
    if (f->fp) {
        f->read_at = !write && n == len ? pos + n : UINT64_MAX;
        f->write_at = write && n == len ? pos + n : UINT64_MAX;
    }
    if (write && n) f->wrote = true;
#ifdef __SWITCH__
    // the stream buffers newlib gives (writable files) and ReadBuffer's (read-only ones), for the record
    if (f->fp && !write) LOG_FIRST(6, "files: %s read through a %d-byte stream buffer", f->xbox.c_str(), f->fp->_bf._size);
#endif
    if (f->sync_io || !off || int64_t(R64(off)) < 0) f->pos = pos + n;
    // MPayne-nx test aid (PC): MP_FILE_TRACE=<part of a path> logs every transfer on matching files
    static const std::string trace = [] {
        const char* t = std::getenv("MP_FILE_TRACE");
        return std::string(t ? t : "");
    }();
    if (!trace.empty() && f->xbox.find(trace) != std::string::npos)
        LOGI("files: %s %s at %llu (%s) %u bytes -> %u, sync %u, event %X apc %X", write ? "write" : "read",
             f->xbox.c_str(), (unsigned long long)pos, off ? (int64_t(R64(off)) < 0 ? "current" : "given") : "none",
             len, n, uint32_t(f->sync_io), event, apc);
    if (write && n < len) return Finish(*f, 0xC000007F, n, event, apc, apc_ctx, iosb);  // disk full
    if (!write && len && !n) return Finish(*f, kEndOfFile, 0, event, apc, apc_ctx, iosb);
    return Finish(*f, kSuccess, n, event, apc, apc_ctx, iosb);
}

KERNEL_EXPORT(219, NtReadFile, 8) { return Transfer(a, false, 0); }
KERNEL_EXPORT(236, NtWriteFile, 8) { return Transfer(a, true, 0); }
// the buffer argument is an array of one page per element
KERNEL_EXPORT(220, NtReadFileScatter, 8) { return Transfer(a, false, a[5]); }
KERNEL_EXPORT(237, NtWriteFileGather, 8) { return Transfer(a, true, a[5]); }

KERNEL_EXPORT(211, NtQueryInformationFile, 5) {
    uint32_t h = a[0], iosb = a[1], out = a[2], len = a[3], cls = a[4];
    auto f = FileFromHandle(h);
    if (!f) return kInvalidHandle;
    std::error_code ec;
    uint64_t size = f->dir ? 0 : f->entry ? f->entry->size : HostSize(f->host, ec);
    if (f->fp) {
        std::fflush(f->fp);
#ifdef __SWITCH__
        size = OpenSize(f->fp, ec);
#else
        size = HostSize(f->host, ec);
#endif
    }
    if (ec) LOG_FIRST(8, "NtQueryInformationFile: no size for %s (%s)", f->host.string().c_str(), ec.message().c_str());
    std::memset(HostPtr(out), 0, len);
    // MPayne-nx: below D:, the kept attributes (Info) for the time
    const bool kept = !f->entry && UnderCd(f->host.string()) && CdCacheOn();
    switch (cls) {
        case 4: {  // FileBasicInformation
            uint64_t t = f->entry ? MountedDisc()->Time() : kept ? Info(f->host.string()).time : HostTime(f->host);
            for (int i = 0; i < 4; i++) W64(out + i * 8, t);
            W32(out + 0x20, f->dir ? 0x10 : 0x80);
            IoStatus(iosb, kSuccess, 0x28);
            return kSuccess;
        }
        case 5:  // FileStandardInformation
            W64(out, (size + 0xFFF) & ~0xFFFull);
            W64(out + 8, size);
            W32(out + 0x10, 1);  // NumberOfLinks
            G<uint8_t>(out + 0x15) = f->dir;  // Directory, after DeletePending
            IoStatus(iosb, kSuccess, 0x18);
            return kSuccess;
        case 14:  // FilePositionInformation
            W64(out, f->pos);
            IoStatus(iosb, kSuccess, 8);
            return kSuccess;
        case 34:  // FileNetworkOpenInformation
            if (f->entry) FillNetworkInfo(out, *f->entry);
            else if (kept) FillNetworkInfo(out, Info(f->host.string()));
            else FillNetworkInfo(out, f->host);
            IoStatus(iosb, kSuccess, 0x38);
            return kSuccess;
        case 22:  // FileModeInformation
        case 16:
            IoStatus(iosb, kSuccess, 4);
            return kSuccess;
        default:
            LOG_FIRST(8, "NtQueryInformationFile: class %u", cls);
            return kInvalidParameter;
    }
}

KERNEL_EXPORT(226, NtSetInformationFile, 5) {
    uint32_t h = a[0], iosb = a[1], in = a[2], cls = a[4];
    auto f = FileFromHandle(h);
    if (!f) return kInvalidHandle;
    if (f->entry && cls != 14 && cls != 4) return kAccessDenied;
    std::error_code ec;
    switch (cls) {
        case 14:  // position
            f->pos = R64(in);
            break;
        case 19:  // allocation: only a size below the end of file cuts it
        case 20:  // end of file
            ForgetInMemory(f->host.string());  // MPayne-nx (2026-11-30): SetInMemoryFilter
            if (f->fp) {
                std::lock_guard<std::mutex> lock(f->io);
                std::fflush(f->fp);
#ifdef __SWITCH__
                uint64_t size = OpenSize(f->fp, ec);
#else
                uint64_t size = HostSize(f->host, ec);
#endif
                if (cls == 20 || R64(in) < size) {
#ifdef __SWITCH__
                    // MPayne-nx (2026-11-28): through the open handle. The card's file system locks a file open for
                    // writing against any other open, so truncate() by its path failed whenever the title cut a file
                    // it holds, and the error was dropped. The game writes its save over the old one and then sets the
                    // end of file: a shorter save kept the longer one's tail, the game read the tail's last 20 bytes
                    // as the save's signature, and every such save failed ("Unable to load saved game", on the console
                    // and on the PC; every console autosave in the slot had stayed at its first, longest size)
                    if (::ftruncate(fileno(f->fp), off_t(R64(in)))) ec = std::error_code(errno, std::generic_category());
#else
                    fs::resize_file(f->host, R64(in), ec);
#endif
                    if (ec)
                        LOG_FIRST(8, "NtSetInformationFile: %s cut to %llu failed: %s", f->xbox.c_str(),
                                  (unsigned long long)R64(in), ec.message().c_str());
                }
            }
            break;
        case 13:  // disposition
            f->delete_on_close = G<uint8_t>(in) != 0;
            if (f->delete_on_close) ForgetInMemory(f->host.string());  // MPayne-nx (2026-11-30)
            break;
        case 10: {  // rename: ReplaceIfExists, RootDirectory, FileName (ANSI_STRING inline)
            uint32_t root = R32(in + 4);
            std::string target = ReadAnsiString(in + 8);
            std::string host = ResolvePath(target, root);
            if (host.empty()) return kObjectPathNotFound;
            if (f->fp) std::fflush(f->fp);
            ForgetCd(f->host.string());
            ForgetCd(host);
            ForgetInMemory(f->host.string());  // MPayne-nx (2026-11-30)
            ForgetInMemory(host);
            fs::rename(f->host, host, ec);
            if (ec) return kAccessDenied;
            f->host = host;
            break;
        }
        case 4:  // basic, times and attributes are not kept
            break;
        default:
            LOG_FIRST(8, "NtSetInformationFile: class %u", cls);
            return kInvalidParameter;
    }
    IoStatus(iosb, kSuccess, 0);
    return kSuccess;
}

KERNEL_EXPORT(218, NtQueryVolumeInformationFile, 5) {
    uint32_t iosb = a[1], out = a[2], len = a[3], cls = a[4];
    std::memset(HostPtr(out), 0, len);
    switch (cls) {
        case 3:  // FileFsSizeInformation: 16 GiB total, 8 GiB free in 16 KiB units
            W64(out, 0x100000);
            W64(out + 8, 0x80000);
            W32(out + 0x10, 32);
            W32(out + 0x14, 512);
            IoStatus(iosb, kSuccess, 0x18);
            return kSuccess;
        case 7:  // FileFsFullSizeInformation
            W64(out, 0x100000);
            W64(out + 8, 0x80000);
            W64(out + 0x10, 0x80000);
            W32(out + 0x18, 32);
            W32(out + 0x1C, 512);
            IoStatus(iosb, kSuccess, 0x20);
            return kSuccess;
        case 1:  // FileFsVolumeInformation
            W32(out + 8, 0x12345678);  // VolumeSerialNumber
            IoStatus(iosb, kSuccess, 0x18);
            return kSuccess;
        case 5:  // FileFsAttributeInformation: attributes, max name, name length, "FATX"
            W32(out, 0);
            W32(out + 4, 42);
            W32(out + 8, 4);
            std::memcpy(HostPtr(out + 12), "FATX", 4);
            IoStatus(iosb, kSuccess, 16);
            return kSuccess;
        default:
            LOG_FIRST(8, "NtQueryVolumeInformationFile: class %u", cls);
            return kInvalidParameter;
    }
}

KERNEL_EXPORT(207, NtQueryDirectoryFile, 10) {
    uint32_t h = a[0], event = a[1], apc = a[2], apc_ctx = a[3], iosb = a[4], out = a[5], len = a[6], cls = a[7],
             mask = a[8], restart = a[9];
    auto f = FileFromHandle(h);
    if (!f || !f->dir) return kInvalidHandle;
    if (cls != 1) {
        LOG_FIRST(8, "NtQueryDirectoryFile: class %u", cls);
        return kInvalidParameter;
    }
    std::string pat = mask ? ReadAnsiString(mask) : "*";
    if (!f->listed || (restart & 0xFF)) {
        f->entries.clear();
        f->disc_entries.clear();
        if (f->entry) {
            for (const Disc::Entry& e : f->entry->children)
                if (WildMatch(pat, e.name)) f->disc_entries.push_back(&e);
        } else {
            std::error_code ec;
            for (auto& e : fs::directory_iterator(f->host, ec))
                if (WildMatch(pat, e.path().filename().string())) f->entries.push_back(e);
            std::sort(f->entries.begin(), f->entries.end());
        }
        f->next = 0;
        f->listed = true;
    }
    if (f->next >= (f->entry ? f->disc_entries.size() : f->entries.size())) {
        IoStatus(iosb, kNoMoreFiles, 0);
        return f->next == 0 ? kNoSuchFile : kNoMoreFiles;
    }
    size_t i = f->next++;
    std::string fname = f->entry ? f->disc_entries[i]->name : f->entries[i].path().filename().string();
    uint32_t need = 0x40 + uint32_t(fname.size());
    if (len < need) return kBufferTooSmall;
    std::memset(HostPtr(out), 0, need);
    // times, sizes and attributes sit at the same place
    if (f->entry) FillNetworkInfo(out + 8, *f->disc_entries[i]);
    else FillNetworkInfo(out + 8, f->entries[i].path());
    // FILE_DIRECTORY_INFORMATION has EndOfFile before AllocationSize, the reverse of the network info
    W32(out + 0x38, R32(out + 8 + 0x30));
    uint64_t alloc = R64(out + 8 + 0x20), eof = R64(out + 8 + 0x28);
    W64(out + 0x28, eof);
    W64(out + 0x30, alloc);
    W32(out + 0x3C, uint32_t(fname.size()));
    std::memcpy(HostPtr(out + 0x40), fname.data(), fname.size());
    IoStatus(iosb, kSuccess, need);
    Complete(event, apc, apc_ctx, iosb);
    return kSuccess;
}

KERNEL_EXPORT(210, NtQueryFullAttributesFile, 2) {
    std::string name = ReadAnsiString(R32(a[0] + 4));
    Target t = Resolve(name, R32(a[0]));
    std::error_code ec;
    // MPayne-nx: below D:, the kept attributes (Info): exists, then FillNetworkInfo's is_directory, time and size
    if (!t.disc && !t.host.empty() && UnderCd(t.host) && CdCacheOn()) {
        const HostInfo i = Info(t.host);
        if (!i.exists) {
            LogMissing(name);
            return kObjectNameNotFound;
        }
        FillNetworkInfo(a[1], i);
        return kSuccess;
    }
    if (t.disc ? !t.entry : t.host.empty() || HostKindOf(t.host) == HostKind::None) {  // MPayne-nx (2026-12-01)
        LogMissing(name);
        return kObjectNameNotFound;
    }
    if (t.disc) FillNetworkInfo(a[1], *t.entry);
    else FillNetworkInfo(a[1], t.host);
    return kSuccess;
}

KERNEL_EXPORT(195, NtDeleteFile, 1) {
    std::string host = ResolvePath(ReadAnsiString(R32(a[0] + 4)), R32(a[0]));
    std::error_code ec;
    ForgetCd(host);
    ForgetInMemory(host);  // MPayne-nx (2026-11-30)
    if (host.empty() || !fs::remove(host, ec)) return kObjectNameNotFound;
    return kSuccess;
}

KERNEL_EXPORT(198, NtFlushBuffersFile, 2) {
    if (auto f = FileFromHandle(a[0]))
        if (f->fp) std::fflush(f->fp);
    IoStatus(a[1], kSuccess, 0);
    return kSuccess;
}

KERNEL_EXPORT(200, NtFsControlFile, 10) {
    IoStatus(a[4], kSuccess, 0);
    return kSuccess;
}

KERNEL_EXPORT(196, NtDeviceIoControlFile, 10) {
    uint32_t iosb = a[4], code = a[5], out = a[8], out_len = a[9];
    LOG_FIRST(16, "NtDeviceIoControlFile: code %08X", code);
    if (out && out_len) std::memset(HostPtr(out), 0, out_len);
    if (code == 0x70000 && out_len >= 0x18) {  // IOCTL_DISK_GET_DRIVE_GEOMETRY
        W64(out, 1000);
        W32(out + 8, 12);
        W32(out + 12, 255);
        W32(out + 16, 63);
        W32(out + 20, 512);
    }
    IoStatus(iosb, kSuccess, out_len);
    return kSuccess;
}

KERNEL_EXPORT(67, IoCreateSymbolicLink, 2) {
    CreateSymbolicLink(ReadAnsiString(a[0]), ReadAnsiString(a[1]));
    return kSuccess;
}

KERNEL_EXPORT(69, IoDeleteSymbolicLink, 1) {
    return DeleteSymbolicLink(ReadAnsiString(a[0])) ? kSuccess : kObjectNameNotFound;
}

KERNEL_EXPORT(203, NtOpenSymbolicLinkObject, 2) {
    std::string name = ObjectName(a[1]);
    std::string target = QuerySymbolicLink(name);
    if (target.empty()) return kObjectNameNotFound;
    auto l = std::make_shared<Link>();
    l->target = target;
    W32(a[0], NewHandle(l));
    return kSuccess;
}

KERNEL_EXPORT(215, NtQuerySymbolicLinkObject, 3) {
    ObjectRef o = FromHandle(a[0]);
    if (!o || o->type != ObjType::SymLink) return kInvalidHandle;
    auto& t = static_cast<Link&>(*o).target;
    uint32_t str = a[1];
    uint16_t maxlen = R16(str + 2);
    if (a[2]) W32(a[2], uint32_t(t.size()));
    if (t.size() > maxlen) return kBufferTooSmall;
    std::memcpy(HostPtr(R32(str + 4)), t.data(), t.size());
    W16(str, uint16_t(t.size()));
    return kSuccess;
}

}  // namespace kernel
