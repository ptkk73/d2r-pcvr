#include "card_log.h"
#include <windows.h>
#include <dxgi1_4.h>
#include <atomic>
#include <cstdio>
#include <string>

namespace framevr::cardlog {
namespace {
constexpr DWORD EveryMs = 10000;
std::atomic<bool> g_started{false};
IDXGIAdapter3* g_adapter = nullptr;   // both written before the thread starts
LogFn g_log = nullptr;

// The few parts of NVIDIA's nvml.h used here (NVML API reference); every call returns 0 for success.
namespace nvml {
using Device = void*;
struct PciInfo {
    char busIdLegacy[16];
    unsigned int domain, bus, device;
    unsigned int deviceId;      // the PCI device id in the high half, the vendor's in the low
    unsigned int subSystemId;
    char busId[32];
};
constexpr int ClockGraphics = 0, ClockMemory = 2;
using InitFn = int (*)();
using CountFn = int (*)(unsigned int*);
using HandleFn = int (*)(unsigned int, Device*);
using PciFn = int (*)(Device, PciInfo*);
using ClockFn = int (*)(Device, int, unsigned int*);
using StateFn = int (*)(Device, int*);
using ReasonsFn = int (*)(Device, unsigned long long*);
}

struct Clocks {
    nvml::Device card = nullptr;   // null: clocks not available
    nvml::ClockFn now = nullptr, most = nullptr;
    nvml::StateFn state = nullptr;
    nvml::ReasonsFn reasons = nullptr;
};

template <class Fn>
Fn Find(HMODULE library, const char* name) { return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(library, name))); }

// The game's card in NVIDIA's list, by its PCI ids (DXGI's and NVML's are the same numbers).
Clocks FindClocks() {
    Clocks clocks;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(g_adapter->GetDesc1(&desc)) || desc.VendorId != 0x10DE) return clocks;
    const HMODULE library = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return clocks;
    const auto init = Find<nvml::InitFn>(library, "nvmlInit_v2");
    const auto count = Find<nvml::CountFn>(library, "nvmlDeviceGetCount_v2");
    const auto handle = Find<nvml::HandleFn>(library, "nvmlDeviceGetHandleByIndex_v2");
    const auto pci = Find<nvml::PciFn>(library, "nvmlDeviceGetPciInfo_v3");
    clocks.now = Find<nvml::ClockFn>(library, "nvmlDeviceGetClockInfo");
    clocks.most = Find<nvml::ClockFn>(library, "nvmlDeviceGetMaxClockInfo");
    clocks.state = Find<nvml::StateFn>(library, "nvmlDeviceGetPerformanceState");
    clocks.reasons = Find<nvml::ReasonsFn>(library, "nvmlDeviceGetCurrentClocksThrottleReasons");
    unsigned int cards = 0;
    if (!init || !count || !handle || !pci || !clocks.now || init() != 0 || count(&cards) != 0) return clocks;
    for (unsigned int i = 0; i < cards; ++i) {
        nvml::Device card = nullptr;
        nvml::PciInfo info{};
        if (handle(i, &card) != 0 || pci(card, &info) != 0 || info.deviceId != ((desc.DeviceId << 16) | desc.VendorId)) continue;
        const bool exact = info.subSystemId == desc.SubSysId;   // two of one model: the maker's id tells them apart
        if (exact || !clocks.card) clocks.card = card;
        if (exact) break;
    }
    return clocks;
}

// Why the card is below its full clock, in NVML's own terms put plainly.
std::string Reasons(unsigned long long bits) {
    static constexpr struct { unsigned long long bit; const char* text; } Names[] = {
        {0x01, "idle"}, {0x02, "a set clock limit"}, {0x04, "power limit"}, {0x08, "hardware slowdown"}, {0x10, "sync boost"},
        {0x20, "heat (driver)"}, {0x40, "heat (hardware)"}, {0x80, "power brake"}, {0x100, "display clock setting"}};
    std::string out;
    for (const auto& n : Names) {
        if (!(bits & n.bit)) continue;
        if (!out.empty()) out += ", ";
        out += n.text;
        bits &= ~n.bit;
    }
    if (bits) {
        char rest[40];
        std::snprintf(rest, sizeof rest, "%sother 0x%llX", out.empty() ? "" : ", ", bits);
        out += rest;
    }
    return out.empty() ? "none" : out;
}

std::string ClockText(const Clocks& clocks) {
    if (!clocks.card) return "clocks not available";
    unsigned int now = 0, most = 0, memory = 0;
    if (clocks.now(clocks.card, nvml::ClockGraphics, &now) != 0) return "clocks not read";
    char part[80];
    std::snprintf(part, sizeof part, "clock %u MHz", now);
    std::string out = part;
    if (clocks.most && clocks.most(clocks.card, nvml::ClockGraphics, &most) == 0) {
        std::snprintf(part, sizeof part, " of %u", most);
        out += part;
    }
    if (clocks.now(clocks.card, nvml::ClockMemory, &memory) == 0) {
        std::snprintf(part, sizeof part, ", memory clock %u MHz", memory);
        out += part;
    }
    int state = 0;
    if (clocks.state && clocks.state(clocks.card, &state) == 0) {
        std::snprintf(part, sizeof part, ", state P%d", state);
        out += part;
    }
    unsigned long long reasons = 0;
    if (clocks.reasons && clocks.reasons(clocks.card, &reasons) == 0) out += ", clock held down by: " + Reasons(reasons);
    return out;
}

DWORD WINAPI Worker(void*) {
    const Clocks clocks = FindClocks();
    constexpr double GB = 1024.0 * 1024.0 * 1024.0;
    for (;;) {
        DXGI_QUERY_VIDEO_MEMORY_INFO local{}, shared{};
        const bool card = SUCCEEDED(g_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local));
        const bool system = SUCCEEDED(g_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared));
        char memory[160] = "memory not read";
        if (card && system)
            std::snprintf(memory, sizeof memory, "memory %.2f of %.2f GB in use, shared %.2f GB", local.CurrentUsage / GB,
                          local.Budget / GB, shared.CurrentUsage / GB);
        g_log(("Frame graphics card: " + std::string(memory) + " | " + ClockText(clocks)).c_str());
        Sleep(EveryMs);
    }
}
}

void Start(IDXGIAdapter3* adapter, LogFn log) {
    if (!adapter || !log || g_started.exchange(true)) return;
    adapter->AddRef();
    g_adapter = adapter;
    g_log = log;
    const HANDLE thread = CreateThread(nullptr, 0, &Worker, nullptr, CREATE_SUSPENDED, nullptr);
    if (!thread) return;
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    ResumeThread(thread);
    CloseHandle(thread);
}
}
