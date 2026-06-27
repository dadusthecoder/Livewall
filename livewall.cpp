// ============================================================================
//  livewall.cpp  –  LiveWall CLI Control Tool
//
//  Build (MinGW):  g++ -std=c++17 -O2 -o livewall.exe livewall.cpp -lkernel32 -luser32
//  Build (MSVC):   cl /std:c++17 /O2 /EHsc livewall.cpp /link kernel32.lib user32.lib
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <iostream>
#include <sstream>
#include <vector>
#include <filesystem>

#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")

static const wchar_t PIPE_NAME[]   = L"\\\\.\\pipe\\LiveWallPipe";
static const wchar_t DAEMON_EXE[]  = L"livewall_daemon.exe";

// ── Send a command to the daemon; returns response string ─────────────────────
static std::string SendCommand(const std::string& cmd) {
    // Wait / retry for pipe to be ready (daemon may be starting)
    for (int tries = 0; tries < 15; ++tries) {
        if (WaitNamedPipeW(PIPE_NAME, 1000)) break;
        Sleep(300);
    }

    HANDLE hPipe = CreateFileW(
        PIPE_NAME,
        GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING, nullptr
    );
    if (hPipe == INVALID_HANDLE_VALUE) return "ERR cannot connect to daemon\n";

    DWORD mode = PIPE_READMODE_MESSAGE;
    SetNamedPipeHandleState(hPipe, &mode, nullptr, nullptr);

    DWORD written = 0;
    WriteFile(hPipe, cmd.c_str(), (DWORD)cmd.size(), &written, nullptr);

    char buf[4096] = {};
    DWORD read = 0;
    ReadFile(hPipe, buf, sizeof(buf)-1, &read, nullptr);
    CloseHandle(hPipe);

    return std::string(buf, read);
}

// ── Start daemon if not already running ───────────────────────────────────────
static bool EnsureDaemonRunning() {
    // Quick probe
    HANDLE h = CreateFileW(PIPE_NAME, GENERIC_READ|GENERIC_WRITE, 0,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return true; // already running
    }

    // Locate daemon exe next to this exe
    wchar_t selfPath[MAX_PATH];
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring dir(selfPath);
    auto sep = dir.find_last_of(L"\\/");
    if (sep != std::wstring::npos) dir.resize(sep + 1);
    std::wstring daemonPath = dir + DAEMON_EXE;

    if (!std::filesystem::exists(daemonPath)) {
        std::cerr << "Error: livewall_daemon.exe not found next to livewall.exe\n";
        return false;
    }

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};

    if (!CreateProcessW(daemonPath.c_str(), nullptr, nullptr, nullptr,
                        FALSE, CREATE_NEW_PROCESS_GROUP | DETACHED_PROCESS,
                        nullptr, nullptr, &si, &pi)) {
        std::cerr << "Error: failed to start daemon (code " << GetLastError() << ")\n";
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    // Wait for pipe to appear
    std::cout << "Starting daemon";
    for (int i = 0; i < 20; ++i) {
        Sleep(300);
        std::cout << '.' << std::flush;
        if (WaitNamedPipeW(PIPE_NAME, 100)) { std::cout << " ready\n"; return true; }
    }
    std::cout << "\nWarning: daemon slow to start; command may fail.\n";
    return true;
}

// ── Resolve a file path to absolute ──────────────────────────────────────────
static std::string AbsPath(const std::string& rel) {
    wchar_t buf[MAX_PATH];
    std::wstring wr(rel.begin(), rel.end());
    if (GetFullPathNameW(wr.c_str(), MAX_PATH, buf, nullptr))
        return std::string(buf, buf + wcslen(buf));
    return rel;
}

// ── Print help ────────────────────────────────────────────────────────────────
static void PrintHelp() {
    std::cout <<
R"(
  LiveWall CLI  –  Control the live wallpaper daemon
  ───────────────────────────────────────────────────
  Usage:  livewall <command> [args]

  Commands:
    start                     Start the daemon and apply wallpaper
    stop                      Pause rendering (desktop shows through)
    quit                      Shut the daemon down completely

    mode particles            Built-in floating particle animation
    mode aurora               Northern-lights aurora animation
    mode matrix               Matrix digital-rain animation
    mode gif  <file.gif>      Play an animated GIF as wallpaper
    mode mp4  <file.mp4>      Play an MP4/MOV/AVI video as wallpaper
                              (accepts relative or absolute paths)

    fps   <1-120>             Set animation frame rate (default: 30)
    status                    Show current mode and state

    help                      Show this message

  Examples:
    livewall mode particles
    livewall mode matrix
    livewall mode gif "C:\Users\You\my_wallpaper.gif"    livewall mode mp4 "C:\Users\You\my_wallpaper.mp4"    livewall fps 24
    livewall status
    livewall quit
)";
}

// ============================================================================
//  MAIN
// ============================================================================
int main(int argc, char* argv[]) {
    if (argc < 2) { PrintHelp(); return 0; }

    std::string verb = argv[1];
    for (auto& c : verb) c = (char)tolower((unsigned char)c);

    // Commands that don't need daemon
    if (verb == "help" || verb == "--help" || verb == "-h") {
        PrintHelp();
        return 0;
    }

    // Build raw command string to send
    std::string daemonCmd;

    if (verb == "start") {
        daemonCmd = "start";
    } else if (verb == "stop") {
        daemonCmd = "stop";
    } else if (verb == "quit") {
        daemonCmd = "quit";
    } else if (verb == "status") {
        daemonCmd = "status";
    } else if (verb == "fps") {
        if (argc < 3) { std::cerr << "Usage: livewall fps <1-120>\n"; return 1; }
        daemonCmd = std::string("fps ") + argv[2];
    } else if (verb == "mode") {
        if (argc < 3) { std::cerr << "Usage: livewall mode <name> [file]\n"; return 1; }
        std::string modeName = argv[2];
        for (auto& c : modeName) c = (char)tolower((unsigned char)c);

        if (modeName == "gif") {
            if (argc < 4) { std::cerr << "Usage: livewall mode gif <file.gif>\n"; return 1; }
            std::string absPath = AbsPath(argv[3]);
            daemonCmd = "mode gif " + absPath;
        } else if (modeName == "mp4") {
            if (argc < 4) { std::cerr << "Usage: livewall mode mp4 <file.mp4>\n"; return 1; }
            std::string absPath = AbsPath(argv[3]);
            daemonCmd = "mode mp4 " + absPath;
        } else {
            daemonCmd = "mode " + modeName;
        }
    } else {
        std::cerr << "Unknown command: " << verb << "\n";
        PrintHelp();
        return 1;
    }

    // Ensure daemon is alive (auto-start if needed)
    if (verb != "quit") {
        if (!EnsureDaemonRunning()) return 1;
    }

    std::string response = SendCommand(daemonCmd);

    // Trim trailing whitespace for display
    while (!response.empty() && (response.back() == '\n' || response.back() == '\r'))
        response.pop_back();

    if (response.substr(0, 2) == "OK") {
        std::cout << "[OK] " << response.substr(3) << "\n";
        return 0;
    } else {
        std::cerr << "[ERR] " << response.substr(std::min<size_t>(4, response.size())) << "\n";
        return 1;
    }
}
