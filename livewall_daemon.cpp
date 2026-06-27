#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <thread>
#include <atomic>
#include <sstream>
#include <algorithm>
#include <memory>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "kernel32.lib")

using namespace Gdiplus;

static const wchar_t PIPE_NAME[]  = L"\\\\.\\pipe\\LiveWallPipe";
static const wchar_t MUTEX_NAME[] = L"LiveWallDaemonMutex";
static const wchar_t WND_CLASS[]  = L"LiveWallRendererClass";

static const UINT WM_REINIT    = WM_USER + 1;  // reinit animation engine
static const UINT WM_SETSTATUS = WM_USER + 2;  // toggle active/inactive
static const UINT WM_DOQUIT    = WM_USER + 3;  // shut daemon down

static std::mutex   g_stateMutex;
static std::string  g_mode      = "particles";
static std::string  g_mediaPath = "";
static int          g_fps       = 30;
static std::atomic<bool> g_active{ false };
static std::atomic<bool> g_running{ true };

static HWND    g_hwnd    = nullptr;
static HDC     g_backDC  = nullptr;
static HBITMAP g_backBMP = nullptr;
static int     g_W = 0, g_H = 0;
static UINT    g_timerID = 1;

// GDI+ token
static ULONG_PTR g_gdipToken = 0;

static inline Color MakeColor(BYTE r, BYTE g, BYTE b, BYTE a = 255) {
    return Color(a, r, g, b);
}

static float Rnd(float lo, float hi) {
    return lo + (float)rand() / RAND_MAX * (hi - lo);
}

struct Particle {
    float x, y, vx, vy, radius;
    BYTE  cr, cg, cb;
    int   life, age;
};

static std::vector<Particle> g_particles;

static BYTE sPalR[] = {100,150,100,255,255,150};
static BYTE sPalG[] = {150,100,255,150,100,255};
static BYTE sPalB[] = {255,255,200,100,150,100};
static const int PAL_SIZE = 6;

static Particle NewParticle(float x = -1.f, float y = -1.f) {
    Particle p;
    int ci = rand() % PAL_SIZE;
    p.x  = (x < 0) ? Rnd(0.f, (float)g_W) : x;
    p.y  = (y < 0) ? Rnd(0.f, (float)g_H) : (float)(g_H + 10);
    p.vx = Rnd(-0.5f, 0.5f);
    p.vy = Rnd(-1.2f, -0.3f);
    p.radius = Rnd(2.f, 7.f);
    p.cr = sPalR[ci]; p.cg = sPalG[ci]; p.cb = sPalB[ci];
    p.life = rand() % 120 + 60;
    p.age  = 0;
    return p;
}

static void InitParticles() {
    g_particles.clear();
    g_particles.reserve(150);
    for (int i = 0; i < 150; ++i)
        g_particles.push_back(NewParticle(Rnd(0.f,(float)g_W), Rnd(0.f,(float)g_H)));
}

static void DrawParticles(Graphics& gfx) {
    SolidBrush bg(MakeColor(10, 10, 26));
    gfx.FillRectangle(&bg, 0, 0, g_W, g_H);

    for (auto& p : g_particles) {
        p.x += p.vx;
        p.y += p.vy;
        p.age++;
        float fade = 1.f - (float)p.age / (float)p.life;
        if (p.age >= p.life || p.y < -10.f) {
            p = NewParticle();
            continue;
        }
        float r = p.radius * fade;
        BYTE  a = (BYTE)(200.f * fade);
        SolidBrush br(Color(a, p.cr, p.cg, p.cb));
        gfx.FillEllipse(&br, p.x - r, p.y - r, 2.f*r, 2.f*r);
    }
}

struct AuroraBand {
    float hue;        // 0-1
    float offset;
    float amp;        // fraction of screen height
    float speed;
};

static std::vector<AuroraBand> g_bands;
static double g_auroraT = 0.0;

static void InitAurora() {
    g_bands = {
        {0.45f, 0.0f, 0.12f, 0.007f},
        {0.55f, 1.0f, 0.09f, 0.011f},
        {0.35f, 2.0f, 0.15f, 0.005f},
        {0.65f, 3.2f, 0.08f, 0.013f},
    };
    g_auroraT = 0.0;
}

static Color HSV(float h, float s, float v, BYTE a = 255) {
    h = fmodf(h, 1.f);
    int   i  = (int)(h * 6.f);
    float f  = h * 6.f - (float)i;
    float p  = v * (1.f - s);
    float q  = v * (1.f - f*s);
    float t  = v * (1.f - (1.f-f)*s);
    float r = 0, g = 0, b = 0;
    switch (i % 6) {
        case 0: r=v; g=t; b=p; break;
        case 1: r=q; g=v; b=p; break;
        case 2: r=p; g=v; b=t; break;
        case 3: r=p; g=q; b=v; break;
        case 4: r=t; g=p; b=v; break;
        case 5: r=v; g=p; b=q; break;
    }
    return Color(a, (BYTE)(r*255), (BYTE)(g*255), (BYTE)(b*255));
}

static void DrawAurora(Graphics& gfx) {
    SolidBrush bg(MakeColor(0, 5, 16));
    gfx.FillRectangle(&bg, 0, 0, g_W, g_H);

    g_auroraT += 0.016;
    const int STEPS = 80;

    for (auto& band : g_bands) {
        std::vector<PointF> pts;
        pts.reserve((STEPS + 1) * 2);

        // Top wave
        for (int i = 0; i <= STEPS; ++i) {
            float x  = (float)i / STEPS * (float)g_W;
            float wy = (float)g_H * 0.35f
                     + sinf((float)i / STEPS * 2.f * 3.14159f
                            + (float)g_auroraT * band.speed * 100.f
                            + band.offset)
                     * (float)g_H * band.amp;
            pts.push_back({x, wy});
        }
        // Bottom wave (reversed)
        for (int i = STEPS; i >= 0; --i) {
            float x  = (float)i / STEPS * (float)g_W;
            float wy = (float)g_H * 0.65f
                     + sinf((float)i / STEPS * 2.f * 3.14159f
                            + (float)g_auroraT * band.speed * 80.f
                            + band.offset + 1.f)
                     * (float)g_H * band.amp * 0.6f;
            pts.push_back({x, wy});
        }

        float hShift = sinf((float)g_auroraT * band.speed) * 0.05f;
        Color col = HSV(band.hue + hShift, 0.7f, 0.8f, 90);
        SolidBrush br(col);
        gfx.FillPolygon(&br, pts.data(), (INT)pts.size());

        band.offset += band.speed;
    }
}

struct MatrixColumn {
    int drop;   // current drop position (in character rows)
    int speed;  // rows per update step (1 or 2)
};

static std::vector<MatrixColumn> g_cols;
static const wchar_t MAT_CHARS[] =
    L"collage ki mkc 0123456789ABCDEF!@#$%&";
static const int MAT_CHAR_LEN = 64;
static const int MAT_FONT_SZ  = 14;
static Font* g_matFont = nullptr;

static void InitMatrix() {
    delete g_matFont;
    g_matFont = new Font(L"Courier New", (REAL)MAT_FONT_SZ, FontStyleBold, UnitPixel);
    int numCols = g_W / MAT_FONT_SZ + 1;
    g_cols.clear();
    g_cols.resize(numCols);
    for (auto& c : g_cols) {
        c.drop  = -(rand() % 50);
        c.speed = 1 + rand() % 2;
    }
}

static void DrawMatrix(Graphics& gfx) {
    SolidBrush bg(MakeColor(0, 0, 0, 220));
    gfx.FillRectangle(&bg, 0, 0, g_W, g_H);

    int rows = g_H / MAT_FONT_SZ + 1;

    for (int ci = 0; ci < (int)g_cols.size(); ++ci) {
        MatrixColumn& col = g_cols[ci];
        float x = (float)(ci * MAT_FONT_SZ);
        int   drop = col.drop;

        // Draw head (bright)
        if (drop >= 0 && drop < rows) {
            wchar_t ch[2] = { MAT_CHARS[rand() % MAT_CHAR_LEN], 0 };
            SolidBrush hd(MakeColor(200, 255, 240));
            gfx.DrawString(ch, 1, g_matFont,
                           PointF(x, (float)(drop * MAT_FONT_SZ)), &hd);
        }

        // Draw trail
        int trailLen = 12 + rand() % 6;
        for (int t = 1; t < trailLen && (drop - t) >= 0; ++t) {
            int row = drop - t;
            wchar_t ch[2] = { MAT_CHARS[rand() % MAT_CHAR_LEN], 0 };
            BYTE green = (BYTE)(255 - t * 22);
            if (green < 20) green = 20;
            SolidBrush tr(Color((BYTE)(200 - t*14), 0, green, (BYTE)(green/4)));
            gfx.DrawString(ch, 1, g_matFont,
                           PointF(x, (float)(row * MAT_FONT_SZ)), &tr);
        }

        col.drop += col.speed;
        if (col.drop * MAT_FONT_SZ > g_H + trailLen * MAT_FONT_SZ) {
            if ((float)rand() / RAND_MAX > 0.85f) {
                col.drop  = -(rand() % 30);
                col.speed = 1 + rand() % 2;
            }
        }
    }
}

// ── GIF / MP4 ────────────────────────────────────────────────────────────────
static Image*            g_gifImage     = nullptr;
static int               g_gifFrameCount = 0;
static int               g_gifFrame      = 0;
static std::vector<DWORD> g_gifDelays;   // ms per frame
static DWORD             g_gifLastTick  = 0;

// ── Simple MP4 stub (placeholder for frame extraction) ────────────────────────
static bool IsMp4File(const std::wstring& path) {
    if (path.size() < 4) return false;
    std::wstring ext(path.end()-4, path.end());
    for (auto& c : ext) c = towlower(c);
    return ext == L".mp4" || ext == L".mov" || ext == L".avi";
}

static void CleanupGif() {
    delete g_gifImage;
    g_gifImage = nullptr;
    g_gifFrameCount = 0;
    g_gifFrame = 0;
    g_gifDelays.clear();
}

static bool LoadGif(const std::wstring& path) {
    CleanupGif();
    g_gifImage = Image::FromFile(path.c_str());
    if (!g_gifImage || g_gifImage->GetLastStatus() != Ok)
        return false;

    GUID dim = FrameDimensionTime;
    g_gifFrameCount = (int)g_gifImage->GetFrameCount(&dim);
    if (g_gifFrameCount <= 0) g_gifFrameCount = 1;

    // Read per-frame delays (in 1/100 s)
    PROPID propId = PropertyTagFrameDelay;
    UINT propSz   = g_gifImage->GetPropertyItemSize(propId);
    if (propSz > 0) {
        std::vector<BYTE> buf(propSz);
        PropertyItem* item = (PropertyItem*)buf.data();
        g_gifImage->GetPropertyItem(propId, propSz, item);
        long* raw = (long*)item->value;
        int   cnt = item->length / 4;
        g_gifDelays.resize(g_gifFrameCount);
        for (int i = 0; i < g_gifFrameCount; ++i)
            g_gifDelays[i] = (DWORD)((i < cnt ? raw[i] : 10) * 10); // ms
    } else {
        g_gifDelays.assign(g_gifFrameCount, 80);
    }

    g_gifLastTick = GetTickCount();
    return true;
}

static void DrawGif(Graphics& gfx) {
    if (!g_gifImage) {
        SolidBrush bg(MakeColor(0,0,0));
        gfx.FillRectangle(&bg, 0, 0, g_W, g_H);
        return;
    }

    // Advance frame if needed
    DWORD now = GetTickCount();
    while (now - g_gifLastTick >= g_gifDelays[g_gifFrame]) {
        g_gifLastTick += g_gifDelays[g_gifFrame];
        g_gifFrame = (g_gifFrame + 1) % g_gifFrameCount;
        GUID dim = FrameDimensionTime;
        g_gifImage->SelectActiveFrame(&dim, g_gifFrame);
    }

    gfx.DrawImage(g_gifImage, 0, 0, g_W, g_H);
}

// ============================================================================
//  RENDER DISPATCH
// ============================================================================
static void RenderFrame() {
    if (!g_backDC || !g_active.load()) return;

    Graphics gfx(g_backDC);
    gfx.SetSmoothingMode(SmoothingModeAntiAlias);
    gfx.SetInterpolationMode(InterpolationModeHighQualityBicubic);

    std::string mode;
    {
        std::lock_guard<std::mutex> lk(g_stateMutex);
        mode = g_mode;
    }

    if      (mode == "particles") DrawParticles(gfx);
    else if (mode == "aurora")    DrawAurora(gfx);
    else if (mode == "matrix")    DrawMatrix(gfx);
    else if (mode == "gif" || mode == "mp4") DrawGif(gfx);
    else {
        // Fallback: black
        SolidBrush bg(MakeColor(0,0,0));
        gfx.FillRectangle(&bg, 0, 0, g_W, g_H);
    }

    // Blit back buffer to wallpaper window
    HDC hdc = GetDC(g_hwnd);
    BitBlt(hdc, 0, 0, g_W, g_H, g_backDC, 0, 0, SRCCOPY);
    ReleaseDC(g_hwnd, hdc);
}

// ============================================================================
//  WORKERW EMBEDDING
// ============================================================================
static HWND FindWorkerW() {
    HWND hProgman = FindWindowW(L"Progman", nullptr);
    SendMessageTimeout(hProgman, 0x052C, 0, 0, SMTO_NORMAL, 1000, nullptr);

    HWND hWorkerW = nullptr;
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        HWND sv = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
        if (sv) {
            *(HWND*)lp = FindWindowExW(nullptr, hwnd, L"WorkerW", nullptr);
            return FALSE;
        }
        return TRUE;
    }, (LPARAM)&hWorkerW);

    return hWorkerW;
}

// ============================================================================
//  INIT / TEARDOWN ANIMATION ENGINE
// ============================================================================
static void TeardownEngine() {
    CleanupGif();
    delete g_matFont; g_matFont = nullptr;
    g_particles.clear();
    g_bands.clear();
    g_cols.clear();
}

static void InitEngine() {
    TeardownEngine();

    std::string mode;
    std::string path;
    {
        std::lock_guard<std::mutex> lk(g_stateMutex);
        mode = g_mode;
        path = g_mediaPath;
    }

    if      (mode == "particles") InitParticles();
    else if (mode == "aurora")    InitAurora();
    else if (mode == "matrix")    InitMatrix();
    else if (mode == "gif" || mode == "mp4") {
        std::wstring wp(path.begin(), path.end());
        if (!LoadGif(wp)) {
            // fallback to particles
            std::lock_guard<std::mutex> lk(g_stateMutex);
            g_mode = "particles";
            InitParticles();
        }
    }
}

// ============================================================================
//  NAMED PIPE SERVER  (runs on its own thread)
// ============================================================================
static std::string TrimNewline(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' '))
        s.pop_back();
    return s;
}

static std::string HandleCommand(const std::string& raw) {
    std::string cmd = TrimNewline(raw);
    if (cmd.empty()) return "ERR empty command\n";

    // Tokenise
    std::istringstream ss(cmd);
    std::string verb;
    ss >> verb;
    for (auto& c : verb) c = (char)tolower(c);

    if (verb == "status") {
        std::lock_guard<std::mutex> lk(g_stateMutex);
        std::string s = "OK active=" + std::string(g_active.load() ? "yes" : "no")
                      + " mode=" + g_mode
                      + " fps=" + std::to_string(g_fps) + "\n";
        return s;
    }

    if (verb == "mode") {
        std::string newMode;
        ss >> newMode;
        for (auto& c : newMode) c = (char)tolower(c);

        std::string accepted[] = {"particles","aurora","matrix","gif","mp4"};
        bool valid = false;
        for (auto& a : accepted) if (a == newMode) { valid = true; break; }
        if (!valid) return "ERR unknown mode (particles|aurora|matrix|gif|mp4)\n";

        std::string mediaPath;
        if (newMode == "gif" || newMode == "mp4") {
            std::getline(ss, mediaPath);
            while (!mediaPath.empty() && mediaPath.front() == ' ')
                mediaPath.erase(mediaPath.begin());
            mediaPath = TrimNewline(mediaPath);
            if (mediaPath.empty()) return std::string("ERR ") + newMode + " requires a file path\n";
        }

        {
            std::lock_guard<std::mutex> lk(g_stateMutex);
            g_mode      = newMode;
            g_mediaPath = mediaPath;
        }
        PostMessageW(g_hwnd, WM_REINIT, 0, 0);
        if (!g_active.load()) PostMessageW(g_hwnd, WM_SETSTATUS, 1, 0);
        return "OK mode=" + newMode + "\n";
    }

    if (verb == "fps") {
        int fps;
        if (!(ss >> fps) || fps < 1 || fps > 120)
            return "ERR fps must be 1-120\n";
        {
            std::lock_guard<std::mutex> lk(g_stateMutex);
            g_fps = fps;
        }
        // Reset timer interval
        KillTimer(g_hwnd, g_timerID);
        SetTimer(g_hwnd, g_timerID, 1000 / fps, nullptr);
        return "OK fps=" + std::to_string(fps) + "\n";
    }

    if (verb == "start") {
        PostMessageW(g_hwnd, WM_REINIT, 0, 0);
        PostMessageW(g_hwnd, WM_SETSTATUS, 1, 0);
        return "OK started\n";
    }

    if (verb == "stop") {
        PostMessageW(g_hwnd, WM_SETSTATUS, 0, 0);
        return "OK stopped\n";
    }

    if (verb == "quit") {
        PostMessageW(g_hwnd, WM_DOQUIT, 0, 0);
        return "OK quitting\n";
    }

    return "ERR unknown command\n";
}

static void PipeServerThread() {
    while (g_running.load()) {
        HANDLE hPipe = CreateNamedPipeW(
            PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            4096, 4096, 0, nullptr
        );
        if (hPipe == INVALID_HANDLE_VALUE) { Sleep(200); continue; }

        if (!ConnectNamedPipe(hPipe, nullptr)) {
            CloseHandle(hPipe);
            continue;
        }

        char buf[4096] = {};
        DWORD read = 0;
        if (ReadFile(hPipe, buf, sizeof(buf)-1, &read, nullptr) && read > 0) {
            std::string response = HandleCommand(std::string(buf, read));
            DWORD written = 0;
            WriteFile(hPipe, response.c_str(), (DWORD)response.size(), &written, nullptr);
        }

        FlushFileBuffers(hPipe);
        DisconnectNamedPipe(hPipe);
        CloseHandle(hPipe);
    }
}

// ============================================================================
//  CLEAR WALLPAPER WINDOW  (paint black when stopped)
// ============================================================================
static void ClearWallpaper() {
    if (!g_backDC) return;
    HDC dc = g_backDC;
    RECT r = {0, 0, g_W, g_H};
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    HDC hdc = GetDC(g_hwnd);
    BitBlt(hdc, 0, 0, g_W, g_H, g_backDC, 0, 0, SRCCOPY);
    ReleaseDC(g_hwnd, hdc);
}

// ============================================================================
//  WINDOW PROCEDURE
// ============================================================================
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_W = GetSystemMetrics(SM_CXSCREEN);
        g_H = GetSystemMetrics(SM_CYSCREEN);

        // Create persistent back buffer
        HDC hdc = GetDC(hwnd);
        g_backDC  = CreateCompatibleDC(hdc);
        g_backBMP = CreateCompatibleBitmap(hdc, g_W, g_H);
        SelectObject(g_backDC, g_backBMP);
        ReleaseDC(hwnd, hdc);

        // Embed in WorkerW
        HWND ww = FindWorkerW();
        if (ww) SetParent(hwnd, ww);

        // Make window transparent to input (allow clicks to pass through)
        SetWindowLongW(hwnd, GWL_EXSTYLE, GetWindowLongW(hwnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);

        // Start animation timer (default 30 fps)
        SetTimer(hwnd, g_timerID, 1000 / 30, nullptr);
        return 0;
    }

    case WM_TIMER:
        RenderFrame();
        return 0;

    case WM_REINIT:
        InitEngine();
        return 0;

    case WM_SETSTATUS:
        g_active.store(wp != 0);
        if (!g_active.load()) ClearWallpaper();
        return 0;

    case WM_DOQUIT:
        g_running.store(false);
        KillTimer(hwnd, g_timerID);
        PostQuitMessage(0);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}


int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    srand((unsigned)time(nullptr));

    // Single-instance guard
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    // Init GDI+
    GdiplusStartupInput gdipInput;
    GdiplusStartup(&g_gdipToken, &gdipInput, nullptr);

    // Register window class
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = WND_CLASS;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&wc);

    // Create wallpaper window (fullscreen, no borders)
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);

    g_hwnd = CreateWindowExW(
        WS_EX_TRANSPARENT,
        WND_CLASS, L"LiveWall",
        WS_POPUP | WS_VISIBLE,
        0, 0, sw, sh,
        nullptr, nullptr, hInst, nullptr
    );

    // Hide from taskbar and alt-tab, but keep visible on desktop
    SetWindowLongW(g_hwnd, GWL_EXSTYLE, 
        GetWindowLongW(g_hwnd, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);

    // Start pipe server thread
    std::thread pipeThread(PipeServerThread);
    pipeThread.detach();

    // Auto-start particles mode
    InitEngine();
    g_active.store(true);

    // Message loop
    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Cleanup
    g_running.store(false);
    TeardownEngine();

    if (g_backBMP) DeleteObject(g_backBMP);
    if (g_backDC)  DeleteDC(g_backDC);

    GdiplusShutdown(g_gdipToken);
    ReleaseMutex(hMutex);
    CloseHandle(hMutex);
    return 0;
}