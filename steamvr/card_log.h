#pragma once
// The graphics card in the frame log, every 10 seconds: the memory the game uses on it against Windows' limit, the
// shared (system) memory it uses, and the card's clocks. Two causes of a long slowdown look alike in the frame times,
// resources moved out of a full card and a card that lowered its clock; these lines tell them apart.
//
// Clocks come from NVIDIA's own library (nvml.dll, part of the driver): other cards log their memory only.
// Read only, on a thread of its own: a slow answer from the driver never holds a frame.
struct IDXGIAdapter3;

namespace framevr::cardlog {
using LogFn = void (*)(const char*);
// Once: later calls do nothing. Keeps its own hold on the adapter.
void Start(IDXGIAdapter3* adapter, LogFn log);
}
