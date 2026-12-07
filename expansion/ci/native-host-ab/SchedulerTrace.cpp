// SPDX-License-Identifier: GPL-2.0-or-later
// Hosted Windows diagnostic. Keep the machine-wide ETL in runner temp.
// Build in an MSVC developer shell with cl /EHsc /std:c++17 /O2 SchedulerTrace.cpp
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#pragma comment(lib, "advapi32.lib")

namespace {
using Tick = long long;
namespace fs = std::filesystem;
const GUID sessionGuid = {0x71654943, 0x8407, 0x47e3, {0x91, 0x65, 0x04, 0x39, 0x25, 0xf1, 0xc6, 0xdc}};
const GUID threadGuid = {0x3d6fa8d1, 0xfe05, 0x11d0, {0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c}};
constexpr wchar_t sessionName[] = L"XsynthNativeHostAB-CSwitch";

void check(ULONG status, const char* operation) {
    if (status != ERROR_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed, Win32 " + std::to_string(status));
}
Tick counter() {
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
// Quote for CreateProcessW with the MSVC argv rules, including trailing backslashes.
std::wstring quote(const std::wstring& value) {
    std::wstring result = L"\"";
    size_t pending = 0;
    for (const wchar_t ch : value) {
        if (ch == L'\\') { ++pending; continue; }
        result.append(ch == L'"' ? pending * 2 + 1 : pending, L'\\');
        result += ch;
        pending = 0;
    }
    result.append(pending * 2, L'\\');
    return result + L"\"";
}
struct Properties {
    EVENT_TRACE_PROPERTIES p{};
    wchar_t name[128]{};
    wchar_t path[1024]{};
};

int capture(const fs::path& etl, int argc, wchar_t** argv) {
    const fs::path owner(etl.wstring() + L".capture");
    if (fs::exists(etl) || fs::exists(owner))
        throw std::runtime_error("Use a fresh ETL filename for each diagnostic process.");
    std::wstring command;
    for (int i = 3; i < argc; ++i) {
        if (i != 3) command += L' ';
        command += quote(argv[i]);
    }
    Properties props;
    if (etl.wstring().size() >= sizeof(props.path) / sizeof(*props.path))
        throw std::runtime_error("ETL path too long");
    wcscpy_s(props.name, sessionName);
    wcscpy_s(props.path, etl.c_str());
    props.p.Wnode.BufferSize = sizeof(props);
    props.p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    props.p.Wnode.Guid = sessionGuid;
    props.p.Wnode.ClientContext = 1; // Raw QPC, comparable to the harness.
    props.p.LoggerNameOffset = offsetof(Properties, name);
    props.p.LogFileNameOffset = offsetof(Properties, path);
    props.p.BufferSize = 128;
    props.p.LogFileMode = EVENT_TRACE_SYSTEM_LOGGER_MODE | EVENT_TRACE_FILE_MODE_SEQUENTIAL;
    props.p.EnableFlags = EVENT_TRACE_FLAG_CSWITCH;
    TRACEHANDLE session{};
    check(StartTraceW(&session, sessionName, &props.p), "StartTraceW");

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    const Tick begin = counter();
    const BOOL launched = CreateProcessW(argv[3], command.data(), nullptr, nullptr, TRUE, 0,
                                         nullptr, nullptr, &startup, &child);
    DWORD launchError = launched ? ERROR_SUCCESS : GetLastError();
    DWORD exitCode = 1;
    if (launched) {
        if (WaitForSingleObject(child.hProcess, INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(child.hProcess, &exitCode))
            launchError = GetLastError();
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    const Tick end = counter();
    check(ControlTraceW(session, nullptr, &props.p, EVENT_TRACE_CONTROL_STOP), "ControlTraceW(STOP)");
    check(launchError, "harness process");
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const bool lost = props.p.EventsLost || props.p.LogBuffersLost || props.p.RealTimeBuffersLost;
    std::ofstream manifest(owner);
    manifest << child.dwProcessId << ' ' << child.dwThreadId << ' ' << begin << ' ' << end << ' '
             << frequency.QuadPart << ' ' << lost << '\n';
    manifest.close();
    if (!manifest) throw std::runtime_error("Could not persist capture identity.");
    std::cout << "captured pid=" << child.dwProcessId << " callback main tid=" << child.dwThreadId
              << " events_lost=" << props.p.EventsLost << " buffers_lost=" << props.p.LogBuffersLost
              << " harness_exit=" << exitCode << '\n';
    return static_cast<int>(exitCode);
}

struct Edge { Tick time; bool running; };
struct Switches {
    DWORD tid{};
    bool incomplete{};
    std::vector<Edge> edges;
};
void WINAPI readSwitch(PEVENT_RECORD event) {
    auto& s = *static_cast<Switches*>(event->UserContext);
    const auto& h = event->EventHeader;
    if (!IsEqualGUID(h.ProviderId, threadGuid) || h.EventDescriptor.Opcode != 36) return;
    // Classic Thread/CSwitch has two 32-bit thread IDs at offsets 0 and 4.
    if (event->UserDataLength < sizeof(DWORD) * 2) { s.incomplete = true; return; }
    DWORD ids[2];
    std::memcpy(ids, event->UserData, sizeof(ids));
    if (ids[0] == ids[1] || (ids[0] != s.tid && ids[1] != s.tid)) return;
    s.edges.push_back({h.TimeStamp.QuadPart, ids[0] == s.tid});
}

struct Interval { const char* status; Tick on, off; unsigned switches; };
// The harness reads QPC on the thread being measured. Bracket each interval with
// observed switches and reject inconsistent state at either callback boundary.
Interval measure(const std::vector<Edge>& edges, Tick begin, Tick end) {
    auto it = std::lower_bound(edges.begin(), edges.end(), begin,
                               [](const Edge& edge, Tick t) { return edge.time < t; });
    if (it == edges.begin() || it == edges.end() || !std::prev(it)->running)
        return {"unbracketed_start", 0, 0, 0};
    bool running = true;
    Tick since = begin, on = 0;
    unsigned count = 0;
    while (it != edges.end() && it->time < end) {
        if (it->running == running)
            return {"inconsistent_switches", 0, 0, 0};
        if (running) on += it->time - since;
        since = it->time;
        running = it->running;
        ++it;
        ++count;
    }
    if (it == edges.end() || !running || it->running)
        return {"unbracketed_end", 0, 0, 0};
    on += end - since;
    return {"ok", on, end - begin - on, count};
}

// NativeHostAB produces plain comma-separated tokens with fixed scene/variant names.
std::vector<std::string> fields(const std::string& line) {
    if (line.find('"') != std::string::npos)
        throw std::runtime_error("Expected unquoted NativeHostAB CSV");
    std::vector<std::string> values;
    std::istringstream stream(line);
    for (std::string field; std::getline(stream, field, ',');) values.push_back(field);
    return values;
}
size_t column(const std::vector<std::string>& header, const std::string& name) {
    const auto it = std::find(header.begin(), header.end(), name);
    if (it == header.end()) throw std::runtime_error("Missing callback CSV column: " + name);
    return size_t(it - header.begin());
}
int correlate(const fs::path& etl, const fs::path& csv, const fs::path& out) {
    DWORD pid, tid;
    Tick captureBegin, captureEnd, freq;
    bool lost;
    std::ifstream manifest(fs::path(etl.wstring() + L".capture"));
    if (!(manifest >> pid >> tid >> captureBegin >> captureEnd >> freq >> lost) || freq <= 0)
        throw std::runtime_error("Missing or invalid capture identity.");
    Switches switches;
    switches.tid = tid;
    EVENT_TRACE_LOGFILEW log{};
    auto fileName = etl.wstring();
    log.LogFileName = fileName.data();
    log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback = readSwitch;
    log.Context = &switches;
    TRACEHANDLE handle = OpenTraceW(&log);
    if (handle == INVALID_PROCESSTRACE_HANDLE) check(GetLastError(), "OpenTraceW");
    const ULONG processed = ProcessTrace(&handle, 1, nullptr, nullptr);
    CloseTrace(handle);
    const auto& h = log.LogfileHeader;
    const bool clockValid = h.ReservedFlags == 1 && h.PerfFreq.QuadPart == freq;
    const bool complete = processed == ERROR_SUCCESS && h.EndTime.QuadPart != 0 &&
                          !h.EventsLost && !h.BuffersLost && !lost && !switches.incomplete;
    std::stable_sort(switches.edges.begin(), switches.edges.end(),
                     [](const Edge& a, const Edge& b) { return a.time < b.time; });
    std::ifstream input(csv);
    std::string line;
    if (!std::getline(input, line)) throw std::runtime_error("Missing callback CSV header.");
    const auto header = fields(line);
    const auto startCol = column(header, "qpc_start"), endCol = column(header, "qpc_end");
    const auto pidCol = column(header, "pid"), tidCol = column(header, "tid");
    const auto freqCol = column(header, "qpc_frequency");
    if (fs::exists(out)) throw std::runtime_error("Use a fresh result CSV filename.");
    std::ofstream result(out);
    result << line << ",scheduler_status,scheduled_us,descheduled_us,switch_edges\n" << std::fixed
           << std::setprecision(3);
    size_t count = 0, valid = 0;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto values = fields(line);
        const bool haveQpc = values.size() > (std::max)({startCol, endCol, freqCol}) &&
                             !values[startCol].empty() && !values[endCol].empty() && !values[freqCol].empty();
        const Tick begin = haveQpc ? std::stoll(values[startCol]) : 0;
        const Tick end = haveQpc ? std::stoll(values[endCol]) : 0;
        Interval m{"ok", 0, 0, 0};
        if (!haveQpc) m.status = "missing_qpc";
        else if (!clockValid || std::stoll(values[freqCol]) != freq) m.status = "clock_mismatch";
        else if (!complete) m.status = "trace_incomplete";
        else if (std::stoul(values.at(pidCol)) != pid || std::stoul(values.at(tidCol)) != tid)
            m.status = "wrong_process_or_thread";
        else if (begin < captureBegin || end > captureEnd || begin >= end)
            m.status = "outside_capture";
        else m = measure(switches.edges, begin, end);
        result << line << ',' << m.status;
        if (std::strcmp(m.status, "ok") == 0) {
            ++valid;
            result << ',' << 1e6 * m.on / freq << ',' << 1e6 * m.off / freq << ',' << m.switches;
        } else result << ",,,";
        result << '\n';
        ++count;
    }
    result.close();
    if (!result || input.bad() || !count) throw std::runtime_error("Incomplete CSV processing.");
    std::cout << "callbacks=" << count << " measured=" << valid << " unknown=" << count - valid
              << " target_edges=" << switches.edges.size() << " etw_status=" << processed
              << " clock=" << h.ReservedFlags << " events_lost=" << h.EventsLost
              << " buffers_lost=" << h.BuffersLost << '\n';
    return valid ? 0 : 2;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc >= 4 && std::wstring(argv[1]) == L"capture")
            return capture(fs::absolute(argv[2]), argc, argv);
        if (argc == 5 && std::wstring(argv[1]) == L"correlate")
            return correlate(argv[2], argv[3], argv[4]);
        std::cerr << "capture TRACE.etl HARNESS.exe [arguments...] | correlate TRACE.etl INPUT.csv OUTPUT.csv\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
