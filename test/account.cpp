// The account: every private kilobyte of the measured island gets an owner. Compiled into the
// bench's island only by `bench.ps1 -Account`; test\account.js reads what it writes.
//  - at start: hooks on RtlAllocateHeap, RtlReAllocateHeap, NtAllocateVirtualMemory(Ex) keep who asked for each block
//  - when the driver says so: the address space, the heaps and the threads go into account-<pid>-<state>.txt beside the exe
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "psapi.lib")

namespace account {
namespace {

constexpr size_t kBlocks = 1 << 20;   // heap blocks seen, by address
constexpr size_t kStacks = 1 << 15;
constexpr size_t kRegions = 1 << 14;   // calls of NtAllocateVirtualMemory
constexpr int kDeep = 24;
struct Stack { ULONG hash; int n; void* at[kDeep]; };
struct Block { const void* p; UINT32 stack; UINT32 size; };
struct Region { const BYTE* base; size_t size; UINT32 stack; };

Stack* stacks;
Block* blocks;
Region* regions;
volatile LONG regionCount;
SRWLOCK lock = SRWLOCK_INIT;

UINT32 who() {   // the caller's stack, as an index; 0: none
    void* at[kDeep];
    ULONG hash = 0;
    const int n = RtlCaptureStackBackTrace(2, kDeep, at, &hash);
    for (size_t i = hash % (kStacks - 1), tries = 0; tries < 64; ++tries, i = (i + 1) % (kStacks - 1)) {
        Stack& s = stacks[i + 1];
        if (!s.n) s.hash = hash, s.n = n, memcpy(s.at, at, sizeof(void*) * n);
        if (s.hash == hash && s.n == n) return static_cast<UINT32>(i + 1);
    }
    return 0;
}

size_t slot(const void* p) { return (reinterpret_cast<ULONG_PTR>(p) >> 4) * 0x9E3779B97F4A7C15ull >> 44; }   // 20 bits: kBlocks

void keep(const void* p, size_t size) {
    if (!p) return;
    AcquireSRWLockExclusive(&lock);
    const UINT32 stack = who();
    for (size_t i = slot(p), tries = 0; tries < 512; ++tries, i = (i + 1) % kBlocks)
        if (!blocks[i].p || blocks[i].p == p) {
            blocks[i] = { p, stack, static_cast<UINT32>(size) };
            break;
        }
    ReleaseSRWLockExclusive(&lock);
}
const Block* find(const void* p) {
    for (size_t i = slot(p), tries = 0; tries < 512; ++tries, i = (i + 1) % kBlocks) {
        if (blocks[i].p == p) return &blocks[i];
        if (!blocks[i].p) break;
    }
    return nullptr;
}

void keepRegion(const void* base, size_t size) {
    const LONG i = InterlockedIncrement(&regionCount) - 1;
    if (i >= static_cast<LONG>(kRegions)) return;
    AcquireSRWLockExclusive(&lock);
    regions[i] = { static_cast<const BYTE*>(base), size, who() };
    ReleaseSRWLockExclusive(&lock);
}

// ---------- the hooks ----------
using AllocFn = void*(NTAPI*)(void*, ULONG, SIZE_T);
using ReallocFn = void*(NTAPI*)(void*, ULONG, void*, SIZE_T);
using NtAllocFn = LONG(NTAPI*)(HANDLE, void**, ULONG_PTR, SIZE_T*, ULONG, ULONG);
using NtAllocExFn = LONG(NTAPI*)(HANDLE, void**, SIZE_T*, ULONG, ULONG, void*, ULONG);
AllocFn realAlloc;
ReallocFn realRealloc;
NtAllocFn realNtAlloc;
NtAllocExFn realNtAllocEx;
char unhooked[128];

void* NTAPI hookAlloc(void* heap, ULONG flags, SIZE_T size) {
    void* p = realAlloc(heap, flags, size);
    keep(p, size);
    return p;
}
void* NTAPI hookRealloc(void* heap, ULONG flags, void* old, SIZE_T size) {
    void* p = realRealloc(heap, flags, old, size);
    keep(p, size);
    return p;
}
LONG NTAPI hookNtAlloc(HANDLE process, void** base, ULONG_PTR zero, SIZE_T* size, ULONG type, ULONG protect) {
    const LONG status = realNtAlloc(process, base, zero, size, type, protect);
    if (status >= 0 && process == GetCurrentProcess()) keepRegion(*base, *size);
    return status;
}
LONG NTAPI hookNtAllocEx(HANDLE process, void** base, SIZE_T* size, ULONG type, ULONG protect, void* more, ULONG count) {
    const LONG status = realNtAllocEx(process, base, size, type, protect, more, count);
    if (status >= 0 && process == GetCurrentProcess()) keepRegion(*base, *size);
    return status;
}

void jump(BYTE* at, const void* to) {   // jmp [rip+0]; dq to
    const BYTE j[6] = { 0xff, 0x25, 0, 0, 0, 0 };
    memcpy(at, j, 6);
    memcpy(at + 6, &to, 8);
}
// `stolen` bytes of whole, position-independent instructions move to a page of their own, checked against what was read on 26300
template <class F> void hook(const char* name, F hookWith, F& real, const BYTE* first, size_t firstBytes, size_t stolen) {
    BYTE* target = reinterpret_cast<BYTE*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), name));
    BYTE* copy = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    DWORD was = 0;
    if (!target || !copy || memcmp(target, first, firstBytes) || !VirtualProtect(target, stolen, PAGE_EXECUTE_READWRITE, &was)) {
        strcat_s(unhooked, name), strcat_s(unhooked, " ");
        return;
    }
    memcpy(copy, target, stolen);
    jump(copy + stolen, target + stolen);
    real = reinterpret_cast<F>(reinterpret_cast<void*>(copy));
    jump(target, reinterpret_cast<void*>(hookWith));
    VirtualProtect(target, stolen, was, &was);
    FlushInstructionCache(GetCurrentProcess(), target, stolen);
}

template <class T> T* table(size_t n) { return static_cast<T*>(VirtualAlloc(nullptr, n * sizeof(T), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)); }

struct Start {
    Start() {
        stacks = table<Stack>(kStacks), blocks = table<Block>(kBlocks), regions = table<Region>(kRegions);
        if (!stacks || !blocks || !regions) return;
        const BYTE alloc[] = { 0x40, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec };
        const BYTE realloc[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x41, 0x56, 0x48, 0x83, 0xec };
        const BYTE stub[] = { 0x4c, 0x8b, 0xd1, 0xb8 };
        hook("RtlAllocateHeap", &hookAlloc, realAlloc, alloc, sizeof alloc, 19);
        hook("RtlReAllocateHeap", &hookRealloc, realRealloc, realloc, sizeof realloc, 21);
        hook("NtAllocateVirtualMemory", &hookNtAlloc, realNtAlloc, stub, sizeof stub, 32);
        hook("NtAllocateVirtualMemoryEx", &hookNtAllocEx, realNtAllocEx, stub, sizeof stub, 32);
    }
};
#pragma warning(suppress : 4073)
#pragma init_seg(lib)   // before the island's own statics
Start start;

// ---------- the report ----------
struct Sum { double commit, ws; };
struct Th { DWORD id; const BYTE* teb; void* start; };
struct Named { const void* at; char text[96]; };
constexpr size_t kSpans = 1 << 14;
enum Kind { Heap, Stacks, Teb, Traced, Untraced, Exec, Image, Mapped, Tool, Kinds };
struct Work {   // what the report itself needs: taken after private bytes are read, so it is not in that number
    Th threads[512];
    Named named[1 << 14];
    double busy[256], count[256], heapCommit[256];
    Sum sum[Kinds];
    bool wanted[kStacks];   // the stacks something still alive names
    ULONG_PTR span[3][kSpans];
    size_t spans[3], privateSpans[3], toolSpans[3];
    PSAPI_WORKING_SET_EX_INFORMATION pages[4096];
};
Named* cache;
void describe(char* out, size_t room, const void* at);
void frame(FILE* f, const void* at) {
    auto& c = cache[(reinterpret_cast<ULONG_PTR>(at) * 0x9E3779B97F4A7C15ull) >> 50];   // 14 bits
    if (c.at != at) describe(c.text, sizeof c.text, at), c.at = at;
    fprintf(f, " %s", c.text);
}
void describe(char* out, size_t room, const void* at) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(at), &m)) {
        strcpy_s(out, room, "jit+0");
        return;
    }
    const BYTE* base = reinterpret_cast<const BYTE*>(m);
    const DWORD rva = static_cast<DWORD>(static_cast<const BYTE*>(at) - base);
    char path[MAX_PATH] = "";
    GetModuleFileNameA(m, path, MAX_PATH);
    const char* file = strrchr(path, '\\');
    int used = sprintf_s(out, room, "%s+%lx", m == GetModuleHandleW(nullptr) ? "island" : file ? file + 1 : path, rva);
    if (m == GetModuleHandleW(nullptr)) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.Size) return;
    const auto* e = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    const auto* functions = reinterpret_cast<const DWORD*>(base + e->AddressOfFunctions);
    const auto* names = reinterpret_cast<const DWORD*>(base + e->AddressOfNames);
    const auto* ordinals = reinterpret_cast<const WORD*>(base + e->AddressOfNameOrdinals);
    DWORD best = 0;
    const char* name = nullptr;
    for (DWORD i = 0; i < e->NumberOfNames; ++i) {
        const DWORD r = functions[ordinals[i]];
        if (r <= rva && r > best) best = r, name = reinterpret_cast<const char*>(base + names[i]);
    }
    if (name && rva - best < 0x2000) _snprintf_s(out + used, room - used, _TRUNCATE, "(%s)", name);
}

struct Live { const void* p; size_t size; int heap; };
struct Alloc { const BYTE* base; int heap; bool teb; int stackOf; };   // what else is known of a private allocation

}  // namespace

int write(int state) {
    PROCESS_MEMORY_COUNTERS_EX2 m{};
    m.cb = sizeof m;
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);

    Work* work = table<Work>(1);
    if (!work) return 0;
    cache = work->named;
    Th* threads = work->threads;
    auto *busy = work->busy, *count = work->count, *heapCommit = work->heapCommit;
    Sum* sum = work->sum;
    bool* wanted = work->wanted;
    auto& span = work->span;
    auto *spans = work->spans, *privateSpans = work->privateSpans, *toolSpans = work->toolSpans;
    PSAPI_WORKING_SET_EX_INFORMATION* pages = work->pages;

    // ---- the threads (before any heap is locked)
    int threadCount = 0;
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || threadCount >= 512) continue;
        const HANDLE t = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (!t) continue;
        struct { LONG status; void* teb; void* rest[4]; } basic{};
        Th th{ te.th32ThreadID, nullptr, nullptr };
        if (query(t, 0, &basic, 48, nullptr) >= 0) th.teb = static_cast<const BYTE*>(basic.teb);
        query(t, 9, &th.start, sizeof th.start, nullptr);
        CloseHandle(t);
        threads[threadCount++] = th;
    }
    CloseHandle(snap);

    // ---- the heaps
    constexpr size_t kLive = 1 << 19, kAllocs = 1 << 14;
    Live* live = table<Live>(kLive);
    Alloc* allocs = table<Alloc>(kAllocs);
    size_t liveCount = 0, allocCount = 0;
    const auto allocation = [&](const void* at) -> Alloc* {   // the private allocation `at` lies in, made if new
        MEMORY_BASIC_INFORMATION b{};
        if (!VirtualQuery(at, &b, sizeof b)) return nullptr;
        const BYTE* base = static_cast<const BYTE*>(b.AllocationBase);
        for (size_t i = 0; i < allocCount; ++i)
            if (allocs[i].base == base) return &allocs[i];
        if (allocCount >= kAllocs) return nullptr;
        allocs[allocCount] = { base, -1, false, 0 };
        return &allocs[allocCount++];
    };
    HANDLE heaps[256];
    const DWORD heapCount = GetProcessHeaps(256, heaps);
    for (DWORD h = 0; h < heapCount && h < 256; ++h) {
        if (Alloc* a = allocation(heaps[h])) a->heap = static_cast<int>(h);
        if (!HeapLock(heaps[h])) continue;
        PROCESS_HEAP_ENTRY e{};
        while (HeapWalk(heaps[h], &e)) {
            if (Alloc* a = allocation(e.lpData)) a->heap = static_cast<int>(h);
            if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
                busy[h] += e.cbData, ++count[h];
                if (liveCount < kLive) live[liveCount++] = { e.lpData, e.cbData, static_cast<int>(h) };
            }
        }
        HeapUnlock(heaps[h]);
    }
    for (int t = 0; t < threadCount; ++t) {
        if (!threads[t].teb) continue;
        if (Alloc* a = allocation(threads[t].teb)) a->teb = true;
        if (Alloc* a = allocation(*reinterpret_cast<void* const*>(threads[t].teb + 0x10))) a->stackOf = static_cast<int>(threads[t].id);
    }
    if (Alloc* a = allocation(reinterpret_cast<void*>(__readgsqword(0x60)))) a->teb = true;

    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    swprintf_s(slash + 1, MAX_PATH - (slash + 1 - path), L"account-%lu-%d.txt", GetCurrentProcessId(), state);
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"w") || !f) return 0;
    fprintf(f, "P %zu %zu %s\n", m.PrivateUsage, m.PrivateWorkingSetSize, unhooked[0] ? unhooked : "hooked");

    // ---- the address space
    constexpr const char* kKinds[Kinds] = { "heaps", "thread stacks", "TEB and PEB", "VirtualAlloc, caller known",
                                            "private, caller unknown", "private executable", "images, written pages", "mapped, written pages",
                                            "the account's own tables" };
    // page tables are charged too: one 4 KB page for every 2 MB, 1 GB and 512 GB span that holds something
    const auto spanned = [&](ULONG_PTR from, ULONG_PTR to, bool isPrivate, bool tool) {
        for (int level = 0; level < 3; ++level) {
            const int shift = 21 + 9 * level;
            for (ULONG_PTR s = from >> shift; s <= (to - 1) >> shift; ++s) {
                size_t i = 0;
                while (i < spans[level] && span[level][i] != s) ++i;
                if (i == spans[level] && i < kSpans) {
                    span[level][spans[level]++] = s;
                    if (isPrivate) ++privateSpans[level];
                    if (tool) ++toolSpans[level];
                }
            }
        }
    };
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    // the images and mapped views come second, so that a span they share with private memory counts as private
    for (int pass = 0; pass < 2; ++pass) {
        MEMORY_BASIC_INFORMATION b{};
        for (const BYTE* at = nullptr; VirtualQuery(at, &b, sizeof b); at = static_cast<const BYTE*>(b.BaseAddress) + b.RegionSize) {
            if (b.State != MEM_COMMIT || (b.Type == MEM_PRIVATE) != (pass == 0)) continue;
            const BYTE* base = static_cast<const BYTE*>(b.BaseAddress);
            const bool writable = (b.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
            double commit = 0, ws = 0;
            ULONG_PTR firstOwn = 0, lastOwn = 0;
            for (size_t done = 0; done < b.RegionSize;) {
                size_t n = 0;
                for (; n < 4096 && done < b.RegionSize; ++n, done += si.dwPageSize) pages[n].VirtualAddress = const_cast<BYTE*>(base + done);
                if (!QueryWorkingSetEx(GetCurrentProcess(), pages, static_cast<DWORD>(n * sizeof pages[0]))) break;
                for (size_t i = 0; i < n; ++i) {
                    const auto& a = pages[i].VirtualAttributes;
                    const bool own = a.Valid && !a.Shared;
                    if (own) ws += si.dwPageSize;
                    // charged: all committed private pages; elsewhere the writable ones and those already written
                    if (b.Type == MEM_PRIVATE || (b.Type == MEM_IMAGE && writable) || (b.Type == MEM_MAPPED && (b.Protect & (PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) || own) {
                        commit += si.dwPageSize;
                        const ULONG_PTR p = reinterpret_cast<ULONG_PTR>(pages[i].VirtualAddress);
                        if (!firstOwn) firstOwn = p;
                        lastOwn = p + si.dwPageSize;
                    }
                }
            }
            const BYTE* ab = static_cast<const BYTE*>(b.AllocationBase);
            // the report's own two tables came after private bytes were read: they are not in that number
            if (!commit || ab == reinterpret_cast<BYTE*>(live) || ab == reinterpret_cast<BYTE*>(allocs) || ab == reinterpret_cast<BYTE*>(work)) continue;
            const bool tool = ab == reinterpret_cast<BYTE*>(stacks) || ab == reinterpret_cast<BYTE*>(blocks) || ab == reinterpret_cast<BYTE*>(regions);
            const Alloc* known = nullptr;
            for (size_t i = 0; i < allocCount && !known; ++i)
                if (allocs[i].base == ab) known = &allocs[i];
            UINT32 stack = 0;
            for (LONG i = 0; i < regionCount && i < static_cast<LONG>(kRegions); ++i)   // the last that reserved or committed here
                if (regions[i].base >= ab && regions[i].base < base + b.RegionSize && (regions[i].base == ab || !stack)) stack = regions[i].stack;
            const Kind kind = tool ? Tool : b.Type == MEM_IMAGE ? Image : b.Type == MEM_MAPPED ? Mapped : known && known->heap >= 0 ? Heap :
                              known && known->stackOf ? Stacks : known && known->teb ? Teb :
                              (b.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ? Exec :
                              stack ? Traced : Untraced;
            sum[kind].commit += commit, sum[kind].ws += ws;
            if (kind == Heap) heapCommit[known->heap] += commit;
            // a mapped or image region's span is where its own pages lie, not where the view begins
            spanned(b.Type == MEM_PRIVATE ? reinterpret_cast<ULONG_PTR>(base) : firstOwn,
                    b.Type == MEM_PRIVATE ? reinterpret_cast<ULONG_PTR>(base) + b.RegionSize : lastOwn, pass == 0, tool);
            char name[MAX_PATH] = "";
            if (b.Type != MEM_PRIVATE) GetMappedFileNameA(GetCurrentProcess(), const_cast<BYTE*>(base), name, MAX_PATH);
            const char* file = strrchr(name, '\\');
            // what a heap leaves at the start of its segments: ffeeffee an NT heap's, ddeeddee a segment heap
            DWORD sign = 0;
            if (kind == Untraced) ReadProcessMemory(GetCurrentProcess(), ab + 0x10, &sign, sizeof sign, nullptr);
            fprintf(f, "R %p %c %.0f %.0f %lx %d %d %u %lx %s\n", b.AllocationBase, b.Type == MEM_IMAGE ? 'I' : b.Type == MEM_MAPPED ? 'M' : 'P', commit, ws,
                    b.Protect, static_cast<int>(kind), known ? known->heap : -1, stack, sign, file ? file + 1 : "-");
            if (stack) wanted[stack] = true;
        }
    }
    double listed = 0;
    for (int k = 0; k < Kinds; ++k) {
        fprintf(f, "C %.0f %.0f %s\n", sum[k].commit, sum[k].ws, kKinds[k]);
        listed += sum[k].commit;
    }
    double priv = 0, all = 0, own = 0;
    for (int level = 0; level < 3; ++level)
        priv += (privateSpans[level] - toolSpans[level]) * 4096.0, all += (spans[level] - toolSpans[level]) * 4096.0, own += toolSpans[level] * 4096.0;
    fprintf(f, "C %.0f %.0f page tables, spans with private memory\n", priv, priv);
    fprintf(f, "C %.0f %.0f page tables, spans with image or mapped pages only\n", all - priv, all - priv);
    fprintf(f, "C %.0f %.0f page tables of the account's tables\n", own, own);
    fprintf(f, "L %.0f\n", listed + all + own);
    for (DWORD h = 0; h < heapCount && h < 256; ++h) {
        ULONG mode = 9;
        HeapQueryInformation(heaps[h], HeapCompatibilityInformation, &mode, sizeof mode, nullptr);
        fprintf(f, "H %lu %.0f %.0f %.0f %lu %d\n", h, heapCommit[h], busy[h], count[h], mode, heaps[h] == GetProcessHeap() ? 1 : 0);
    }
    for (size_t i = 0; i < liveCount; ++i) {
        const Block* k = find(live[i].p);
        if (k) wanted[k->stack] = true;
        fprintf(f, "B %d %zu %u\n", live[i].heap, live[i].size, k ? k->stack : 0);
    }
    for (size_t i = 1; i < kStacks; ++i) {
        if (!stacks[i].n || !wanted[i]) continue;
        fprintf(f, "S %zu", i);
        for (int k = 0; k < stacks[i].n; ++k) frame(f, stacks[i].at[k]);
        fprintf(f, "\n");
    }
    for (int t = 0; t < threadCount; ++t) {
        const BYTE* teb = threads[t].teb;
        const size_t stack = teb ? *reinterpret_cast<const BYTE* const*>(teb + 8) - *reinterpret_cast<const BYTE* const*>(teb + 0x10) : 0;
        fprintf(f, "T %lu %zu", threads[t].id, stack);
        frame(f, threads[t].start);
        fprintf(f, "\n");
    }
    fclose(f);
    VirtualFree(live, 0, MEM_RELEASE), VirtualFree(allocs, 0, MEM_RELEASE), VirtualFree(work, 0, MEM_RELEASE);
    return 1;
}

}  // namespace account
