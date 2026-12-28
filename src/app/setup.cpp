// The questions and the progress of the first start's setup (setup.h). The answers are kept in resources\setup.txt, and
// tools/setup/setup.py keeps what is done in setup_done.txt beside it, so a setup that was stopped carries on.
#include "app/setup.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "app/app.h"
#include "app/game_icon.h"
#include "app/update.h"
#include "common/options.h"
#include "common/version.h"
#include "core/input.h"
#include "core/log.h"
#include "image_symbols.h"
#include "kernel/disc.h"

namespace setup {

namespace {

namespace fs = std::filesystem;

// as the window that compiles the game's code (game_code.cpp)
constexpr COLORREF kBackground = RGB(33, 8, 10), kText = RGB(255, 217, 176), kDim = RGB(173, 92, 84);
constexpr COLORREF kBarEmpty = RGB(56, 15, 13), kBarFull = RGB(189, 82, 28);
constexpr int kWide = 520, kMargin = 10, kRow = 20;  // at 96 DPI
constexpr float kFadeMs = 120;
constexpr UINT kTold = WM_APP + 1, kEnded = WM_APP + 2;
// RetroWars, whose installer the player puts in assets: the one file tools/retrowars reads
constexpr wchar_t kRetroWars[] = L"RetroWar_Installer_Beta.exe";
constexpr uintmax_t kRetroWarsSize = 830167678;
constexpr int kLeave = -1;  // the page was closed

fs::path Tools() { return app::ExeDir() / "tools"; }
fs::path Python() { return Tools() / "python" / "python.exe"; }
fs::path Script() { return Tools() / "setup" / "setup.py"; }
fs::path Answers() { return app::ExeDir() / "resources" / "setup.txt"; }
fs::path DoneList() { return app::ExeDir() / "resources" / "setup_done.txt"; }

// of this release, as setup.py's build_of() has it
std::string Build() {
    WIN32_FILE_ATTRIBUTE_DATA of{};
    GetFileAttributesExW((app::ExeDir() / "nightfireRuntime.dll").c_str(), GetFileExInfoStandard, &of);
    uint64_t ticks = uint64_t(of.ftLastWriteTime.dwHighDateTime) << 32 | of.ftLastWriteTime.dwLowDateTime;
    return std::to_string(ticks / 10000000 - 11644473600);
}

bool OnCommandLine(const wchar_t* word) { return std::wcsstr(GetCommandLineW(), word) != nullptr; }

bool Here() {
    std::error_code ec;
    return std::string_view(IMAGE_XBE) == "default.xbe" && !OnCommandLine(L"--relaunched") && app::Instance() <= 1 &&
           fs::exists(Python(), ec) && fs::exists(Script(), ec);
}

std::wstring Wide(std::string_view text) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()));
    return out;
}

std::string Utf8(std::wstring_view text) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

// the value of "key=" in a file of such lines
std::string Value(const fs::path& file, std::string_view key) {
    std::ifstream f(file);
    for (std::string line; std::getline(f, line);)
        if (line.size() > key.size() && line.starts_with(key) && line[key.size()] == '=') return line.substr(key.size() + 1);
    return {};
}

// --- a page: a heading, text, boxes to tick or a bar, and buttons ---

struct Check {
    std::wstring label, detail;
    bool* on;
    int least = 0, most = 0;  // the minutes it takes on a fast PC and on a slow one; none for a setting
};

struct Page {
    std::wstring heading, text;
    std::vector<Check> checks;
    std::vector<std::wstring> buttons;  // left to right; Enter's is the first, or main
    bool bar = false, ready = false, times = false;  // ready: nothing is left to wait for
    Check tick{};  // one beside the buttons
    int x = -1, y = -1;  // the buttons a controller's X and Y pick; A picks the one in focus, B leaves, X else ticks the tick
    int wide = kWide;
    size_t main = 0;  // the button Enter and A press while none has the focus
    std::wstring note;  // below the boxes to tick, in the dim colour
};

struct Window {
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    const Page* page = nullptr;
    std::vector<RECT> boxes;  // of the checks, the tick beside the buttons and the buttons
    std::vector<float> glow;  // how lit each is, fading with the cursor over it
    ULONGLONG lit = 0;  // when that was last seen to
    size_t focus = 0;
    bool keys = false;  // the keyboard is in use, so the focus shows
    int picked = kLeave;
    bool done = false;
    float part = 0;
    std::wstring left;  // the time
    uint16_t held = 0;  // a controller's face buttons
} g;

int Px(int at96) { return MulDiv(at96, int(GetDpiForWindow(g.hwnd)), 96); }

void Fill(HDC dc, const RECT& box, COLORREF colour) {
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &box, brush);
    DeleteObject(brush);
}

std::wstring Minutes(int least, int most) {
    auto one = [](int m) { return m < 60 ? std::to_wstring(m) + L" min" : std::to_wstring((m + 30) / 60) + L" h"; };
    return (most < 60 ? std::to_wstring(least) : one(least)) + L" to " + one(most);
}

COLORREF Mix(COLORREF from, COLORREF to, float part) {
    auto channel = [&](int a, int b) { return int(float(a) + float(b - a) * part); };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)), channel(GetBValue(from), GetBValue(to)));
}

float Glow(size_t box) { return g.keys && g.focus == box ? 1.0f : box < g.glow.size() ? g.glow[box] : 0.0f; }

void Line(HDC dc, RECT row, const std::wstring& text, COLORREF colour, UINT align, bool draw) {
    SetTextColor(dc, colour);
    if (draw) DrawTextW(dc, text.c_str(), int(text.size()), &row, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

// draws wrapped text, or only measures it; its height
int Words(HDC dc, RECT box, const std::wstring& text, COLORREF colour, UINT how, bool draw) {
    SetTextColor(dc, colour);
    RECT size = box;
    int high = DrawTextW(dc, text.c_str(), int(text.size()), &size, how | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    if (draw) {
        box.bottom = box.top + high;
        DrawTextW(dc, text.c_str(), int(text.size()), &box, how | DT_WORDBREAK | DT_NOPREFIX);
    }
    return high;
}

// a box to tick as the compile window has it, and what it says; how high that is
int Tick(HDC dc, int left, int top, int right, const std::wstring& label, bool on, bool draw) {
    float glow = Glow(g.boxes.size());
    int side = Px(10), x = left + Px(15), high = Px(kRow);
    if (draw) {
        RECT box{left, top + (high - side) / 2, left + side, top + (high - side) / 2 + side};
        Fill(dc, box, Mix(kBarEmpty, kBarFull, glow));
        InflateRect(&box, -side / 4, -side / 4);
        if (on) Fill(dc, box, Mix(kBarFull, kBackground, glow));
    }
    Line(dc, {x, top, right, top + high}, label, kText, DT_LEFT, draw);
    return high;
}

// the whole page from top to bottom, drawn or only laid out; its height
int Lay(HDC dc, int wide, bool draw) {
    const Page& p = *g.page;
    int m = Px(kMargin), y = m, row = Px(kRow);
    g.boxes.clear();
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, g.font);
    Line(dc, {m, y, wide - m, y + row}, p.heading, kText, DT_LEFT, draw);
    y += row;
    if (p.bar) {
        Line(dc, {m, y, wide - m, y + row}, p.text, kDim, DT_LEFT, draw);
        y += row + m / 2;
        RECT bar{m, y, wide - m, y + m};
        if (draw) {
            Fill(dc, bar, kBarEmpty);
            bar.right = bar.left + LONG(float(bar.right - bar.left) * g.part);
            Fill(dc, bar, kBarFull);
        }
        y += m + m / 2;
        if (!p.ready) {
            Line(dc, {m, y, wide - m, y + row}, std::to_wstring(int(g.part * 100)) + L"%", kDim, DT_LEFT, draw);
            Line(dc, {m, y, wide - m, y + row}, g.left, kDim, DT_RIGHT, draw);
            y += row + m / 2;
        }
    } else y += Words(dc, {m, y, wide - m, y}, p.text, kDim, DT_LEFT, draw) + m;
    int least = 0, most = 0;
    for (const Check& c : p.checks) {
        int top = y;
        if (c.most) Line(dc, {m, y, wide - m, y + row}, Minutes(c.least, c.most), kText, DT_RIGHT, draw);
        y += Tick(dc, m, y, wide - m, c.label, *c.on, draw);
        if (*c.on) least += c.least, most += c.most;
        if (!c.detail.empty()) y += Words(dc, {m + Px(15), y, wide - m, y}, c.detail, kDim, DT_LEFT, draw);
        g.boxes.push_back({m, top, wide - m, y});
        y += m / 2;
    }
    if (!p.note.empty()) y += m / 2 + Words(dc, {m, y + m / 2, wide - m, y}, p.note, kDim, DT_LEFT, draw) + m;
    if (p.times) {
        std::wstring all = most ? L"All that is ticked: " + Minutes(least, most) : L"Nothing to make is ticked";
        Line(dc, {m, y, wide - m, y + row}, all, kText, DT_RIGHT, draw);
        y += row + m / 2;
    }
    if (p.tick.on) {  // beside the buttons
        SIZE size;
        GetTextExtentPoint32W(dc, p.tick.label.c_str(), int(p.tick.label.size()), &size);
        Tick(dc, m, y, wide - m, p.tick.label, *p.tick.on, draw);
        g.boxes.push_back({m, y, m + Px(15) + size.cx, y + row});
    }
    size_t first = g.boxes.size();
    g.boxes.resize(first + p.buttons.size());
    int x = wide - m;
    for (size_t i = p.buttons.size(); i--;) {
        SIZE size;
        GetTextExtentPoint32W(dc, p.buttons[i].c_str(), int(p.buttons[i].size()), &size);
        RECT& box = g.boxes[first + i] = {x - std::max(int(size.cx) + Px(24), Px(80)), y, x, y + row};
        x = box.left - m;
        if (!draw) continue;
        float glow = Glow(first + i);
        Fill(dc, box, Mix(kBarEmpty, kBarFull, glow));
        Line(dc, box, p.buttons[i], Mix(kText, kBackground, glow), DT_CENTER, draw);
    }
    return y + row + m;
}

void Paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(g.hwnd, &ps);
    RECT client;
    GetClientRect(g.hwnd, &client);
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
    HGDIOBJ old_bitmap = SelectObject(memory, bitmap), old_font = SelectObject(memory, g.font);
    Fill(memory, client, kBackground);
    if (g.page) Lay(memory, client.right, true);
    BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old_font);
    SelectObject(memory, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
    EndPaint(g.hwnd, &ps);
}

void Pick(int button) {
    g.picked = button;
    g.done = true;
}

void Press(size_t item) {
    const Page& p = *g.page;
    size_t first = g.boxes.size() - p.buttons.size();
    if (item >= first) return Pick(int(item - first));
    bool* on = item < p.checks.size() ? p.checks[item].on : p.tick.on;
    *on = !*on;
}

void Key(WPARAM key) {
    size_t count = g.boxes.size();
    if (!g.page || !count) return;
    size_t first = count - g.page->buttons.size();
    bool back = key == VK_UP || key == VK_LEFT || (key == VK_TAB && GetKeyState(VK_SHIFT) < 0);
    if (back || key == VK_DOWN || key == VK_RIGHT || key == VK_TAB) {
        if (g.keys) g.focus = (g.focus + (back ? count - 1 : 1)) % count;
        g.keys = true;
    } else if (key == VK_SPACE && g.keys) Press(g.focus);
    else if (key == VK_RETURN) Press(g.keys && g.focus >= first ? g.focus : first + g.page->main);
    else if (key == VK_ESCAPE) Pick(kLeave);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// the cursor is read, so leaving the window or another window over it unlights too
void Light() {
    ULONGLONG now = GetTickCount64();
    float step = float(now - g.lit) / kFadeMs;
    g.lit = now;
    POINT at;
    GetCursorPos(&at);
    bool over = WindowFromPoint(at) == g.hwnd, changed = false;
    ScreenToClient(g.hwnd, &at);
    g.glow.resize(g.boxes.size());
    for (size_t i = 0; i < g.boxes.size(); i++) {
        float was = g.glow[i];
        g.glow[i] = std::clamp(was + (over && PtInRect(&g.boxes[i], at) ? step : -step), 0.0f, 1.0f);
        changed |= was != g.glow[i];
    }
    if (changed) InvalidateRect(g.hwnd, nullptr, FALSE);
}

// a controller as the compile window reads one: A, B, X and Y as the page says
void Pad() {
    uint16_t now = input::HeldOnAnyController(), pressed = uint16_t(now & ~g.held);
    g.held = now;
    // pads are read with the window behind others too: only the player looking at it picks
    if (!g.page || !pressed || g.done || g.boxes.empty() || GetForegroundWindow() != g.hwnd) return;
    const Page& p = *g.page;
    size_t first = g.boxes.size() - p.buttons.size();
    if (pressed & 0x1000) Press(g.keys && g.focus >= first ? g.focus : first + p.main);  // A
    else if (pressed & 0x2000) Pick(kLeave);                                       // B
    else if ((pressed & 0x8000) && p.y >= 0 && size_t(p.y) < p.buttons.size()) Pick(p.y);
    else if ((pressed & 0x4000) && p.x >= 0 && size_t(p.x) < p.buttons.size()) Pick(p.x);
    else if ((pressed & 0x4000) && p.tick.on) Press(first - 1);  // X: the tick beside the buttons
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: Paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_KEYDOWN: Key(wp); return 0;
        case WM_TIMER:
            Light();
            Pad();
            return 0;
        case WM_LBUTTONUP: {
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            g.keys = false;
            for (size_t i = 0; i < g.boxes.size(); i++)
                if (PtInRect(&g.boxes[i], at)) {
                    Press(i);
                    break;
                }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE: Pick(kLeave); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void Open() {
    if (g.hwnd) return;
    input::Init();
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    wc.lpszClassName = L"007NightfireSetup";
    RegisterClassExW(&wc);
    g.hwnd = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             0, 0, 100, 100, nullptr, nullptr, inst, nullptr);
    UINT dpi = GetDpiForWindow(g.hwnd);
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    g.font = CreateFontIndirectW(&metrics.lfMessageFont);
    SetTimer(g.hwnd, 1, 16, nullptr);
    app::ShowGameIcon(g.hwnd);
}

void Close() {
    if (!g.hwnd) return;
    DestroyWindow(g.hwnd);
    DeleteObject(g.font);
    g = {};
}

// puts a page up in a window as high as it needs, in the middle of the screen when that is not open yet
void Put(const Page& page) {
    Open();
    g.page = &page;
    g.glow.clear();
    g.keys = g.done = false;
    g.picked = kLeave;
    g.held = input::HeldOnAnyController();  // a button still down from before does not pick
    HDC dc = GetDC(g.hwnd);
    RECT r{0, 0, Px(page.wide), Lay(dc, Px(page.wide), false)};
    ReleaseDC(g.hwnd, dc);
    g.focus = g.boxes.size() - page.buttons.size() + page.main;
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(g.hwnd, GWL_STYLE)), FALSE, 0, GetDpiForWindow(g.hwnd));
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(g.hwnd, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, SWP_NOZORDER);
    ShowWindow(g.hwnd, SW_SHOW);
    SetForegroundWindow(g.hwnd);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// the button picked, or kLeave
int Show(const Page& page) {
    Put(page);
    MSG msg;
    while (!g.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return g.picked;
}

void Tell(const std::wstring& text) { MessageBoxW(g.hwnd, text.c_str(), app::kGame.short_title, MB_ICONWARNING); }

// Windows' own window for a disc image or a folder; empty when the player thinks again
fs::path Browse(bool folder, const wchar_t* title, COMDLG_FILTERSPEC kind = {L"Disc images (*.iso)", L"*.iso"}) {
    fs::path out;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
        dialog->SetTitle(title);
        if (!folder) dialog->SetFileTypes(1, &kind);
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(g.hwnd)) && SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
            CoTaskMemFree(path);
            item->Release();
        }
        dialog->Release();
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return out;
}

// held by the copy of the game that asks or makes the extras in this folder; false for another one meanwhile
class OneAtATime {
public:
    OneAtATime() {
        size_t folder = std::hash<std::wstring>{}(fs::weakly_canonical(app::ExeDir()).wstring());
        mutex_ = CreateMutexW(nullptr, FALSE, (std::wstring(app::kGame.name) + L"-Setup-" + std::to_wstring(folder)).c_str());
        DWORD got = mutex_ ? WaitForSingleObject(mutex_, 0) : WAIT_FAILED;
        held_ = got != WAIT_TIMEOUT;  // one that could not be made holds nobody back
        owned_ = got == WAIT_OBJECT_0 || got == WAIT_ABANDONED;
    }
    ~OneAtATime() {
        if (owned_) ReleaseMutex(mutex_);
        if (mutex_) CloseHandle(mutex_);
    }
    OneAtATime(const OneAtATime&) = delete;
    OneAtATime& operator=(const OneAtATime&) = delete;
    explicit operator bool() const { return held_; }

private:
    HANDLE mutex_ = nullptr;
    bool held_ = false;
    bool owned_ = false;
};

// with Windows' progress window
bool Copy(const std::wstring& from, const fs::path& to) {
    std::wstring source = from + L'\0', target = to.wstring() + L'\0';
    SHFILEOPSTRUCTW op{};
    op.hwnd = g.hwnd;
    op.wFunc = FO_COPY;
    op.pFrom = source.c_str();
    op.pTo = target.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR;
    return !SHFileOperationW(&op) && !op.fAnyOperationsAborted;
}

// --- the tool ---

std::wstring Quote(const fs::path& path) {
    std::wstring text = path.wstring();
    if (text.ends_with(L'\\')) text += L'\\';  // a drive: the last one would take the quote's meaning
    return L"\"" + text + L"\"";
}

std::wstring Command(const std::wstring& arguments) {
    return Quote(Python()) + L" -E -s -X utf8 " + Quote(Script()) + L" " + arguments;
}

// setup.py and all it starts, which end with it or with the game
class Tool {
public:
    bool Start(std::wstring command) {
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        HANDLE write = nullptr;
        CreatePipe(&out_, &write, &inherit, 0);
        SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = write;
        PROCESS_INFORMATION pi{};
        DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS;
        bool ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, flags, nullptr, app::ExeDir().c_str(), &si, &pi);
        CloseHandle(write);
        if (!ok) {
            LOGE("Setup: could not start %ls (%lu)", command.c_str(), GetLastError());
            return false;
        }
        AssignProcessToJobObject(job_, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
        return true;
    }
    // each line it says, until it ends; whether it ended well
    bool Read(const std::function<void(const std::string&)>& line) {
        std::string text;
        char part[4096];
        for (DWORD n = 0; ReadFile(out_, part, sizeof(part), &n, nullptr) && n;) {
            text.append(part, n);
            for (size_t end; (end = text.find('\n')) != std::string::npos; text.erase(0, end + 1)) {
                std::string one = text.substr(0, end);
                if (one.ends_with('\r')) one.pop_back();
                line(one);
            }
        }
        DWORD code = 1;
        WaitForSingleObject(process_, INFINITE);
        GetExitCodeProcess(process_, &code);
        return code == 0;
    }
    void Stop() { TerminateJobObject(job_, 1); }
    ~Tool() {
        for (HANDLE h : {process_, out_, job_})
            if (h) CloseHandle(h);
    }

private:
    HANDLE job_ = nullptr, out_ = nullptr, process_ = nullptr;
};

// whether the PC version's files can be read there; what is wrong otherwise
bool IsPcVersion(const fs::path& path, std::wstring& why) {
    Tool tool;
    if (!tool.Start(Command(L"--check-pc " + Quote(path)))) return false;
    return tool.Read([&](const std::string& line) {
        if (!line.empty()) why = Wide(line);
    });
}

// --- the questions ---

fs::path AskForPcVersion() {
    Page page{L"Do you also have the PC version of Nightfire?",
              L"It adds twelve multiplayer maps, its characters with Q and Zoe, the P90, the silenced MAC-10 and the minigun with their "
              L"sounds, and its P99. Pick its disc image, or the drive or folder it is in. The game runs without it too.",
              {}, {L"Disc image...", L"Folder or drive...", L"I don't have it"}};
    for (;;) {
        int pick = Show(page);
        if (pick != 0 && pick != 1) return {};
        fs::path path = Browse(pick == 1, L"The PC version of Nightfire");
        if (path.empty()) continue;
        std::wstring why = L"It could not be read.";
        if (IsPcVersion(path, why)) return path;
        Tell(L"The PC version of Nightfire was not found there.\n\n" + why);
    }
}

bool HasRetroWars() {
    std::error_code ec;
    return fs::file_size(app::ExeDir() / "assets" / kRetroWars, ec) == kRetroWarsSize && !ec;
}

// RetroWars' installer, put in the assets folder; true when it is there
bool AskForRetroWars() {
    if (HasRetroWars()) return true;
    Page page{L"Do you also have RetroWars?",
              L"Its open beta installer, RetroWar_Installer_Beta.exe, adds twelve multiplayer maps, the Sniper, Medic and Engineer, "
              L"and fifteen weapons. It is unpacked, not installed. Pick the file; the game runs without it too.",
              {}, {L"Installer...", L"I don't have it"}};
    for (;;) {
        if (Show(page) != 0) return false;
        fs::path path = Browse(false, L"RetroWar_Installer_Beta.exe", {L"RetroWars installer (*.exe)", L"*.exe"});
        if (path.empty()) continue;
        std::error_code ec;
        if (fs::file_size(path, ec) != kRetroWarsSize || ec) {
            Tell(L"That is not the RetroWars installer that can be used: it should be RetroWar_Installer_Beta.exe, 830,167,678 bytes.");
            continue;
        }
        const fs::path assets = app::ExeDir() / "assets", to = assets / kRetroWars;
        fs::create_directories(assets, ec);
        fs::remove(to, ec);
        // on the same drive it takes no more space: a second name for the same file
        if (CreateHardLinkW(to.c_str(), path.c_str(), nullptr) || Copy(path.wstring(), to)) return true;
    }
}

}  // namespace

void LookForUpdate() {
    if (Here() && game::Opt().check_updates) update::Look();
}

namespace {

// --- the update: the game downloads and checks the zip, tools/setup/update.py unpacks it, then installs it once the game
// has closed, from a copy of itself and its Python in update\runner, and starts the game again ---

fs::path UpdateDir() { return app::ExeDir() / "update"; }
fs::path Runner() { return UpdateDir() / "runner"; }

std::wstring Mb(uint64_t bytes) { return std::to_wstring((bytes + (1 << 19)) >> 20); }

// update.py with the release's Python, or the copy an install runs on
std::wstring Helper(const fs::path& python, const fs::path& script, const std::wstring& arguments) {
    return Quote(python) + L" -E -s -X utf8 " + Quote(script) + L" " + arguments;
}

// the command line without the exe, for the restart
std::wstring Arguments() {
    std::wstring_view line = GetCommandLineW();
    size_t end = line.starts_with(L'"') ? line.find(L'"', 1) : line.find(L' ');
    line = end == std::wstring_view::npos ? std::wstring_view() : line.substr(end + 1);
    while (!line.empty() && line.front() == L' ') line.remove_prefix(1);
    return std::wstring(line);
}

// the old release is back on the disk, and this process may run on a mix of the two
bool StartAgain() {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring line = Quote(self) + L" " + Arguments();
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, app::ExeDir().c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// an earlier update's end: what it says, and what it leaves behind; false when the game has been started again
bool Finish() {
    std::error_code ec;
    const fs::path dir = UpdateDir(), result = dir / "result.txt", journal = dir / "journal.txt";
    if (!fs::exists(dir, ec)) return true;
    // an install cut short: its moves are put back, unless it is still at them (they take seconds)
    if (fs::exists(journal, ec) && !fs::exists(result, ec)) {
        if (fs::file_time_type::clock::now() - fs::last_write_time(journal, ec) < std::chrono::minutes(2)) return true;
        bool copy = fs::exists(Runner() / "python.exe", ec) && fs::exists(Runner() / "update.py", ec);
        Tool tool;
        if (tool.Start(copy ? Helper(Runner() / "python.exe", Runner() / "update.py", L"rollback")
                            : Helper(Python(), Tools() / "setup" / "update.py", L"rollback")))
            tool.Read([](const std::string&) {});
        if (fs::exists(result, ec) && StartAgain()) return false;  // which tells of it
    }
    std::string stuck;
    if (fs::exists(result, ec)) {
        std::string outcome = Value(result, "result"), version = Value(result, "version");
        stuck = Value(result, "stuck");
        if (outcome == "ok") LOGR("Update: %s is installed, over %s", version.c_str(), Value(result, "previous").c_str());
        else {
            std::string why = Value(result, "why");
            LOGE("Update: %s was not installed: %s", version.c_str(), why.c_str());
            std::wstring text = (version.empty() || version == "?" ? L"The update" : L"Enhanced " + Wide(version)) + L" could not be installed: " + Wide(why) + L"\n\n";
            text += stuck.empty() ? L"You still have " + Wide(kEnhancedVersion) + L", as it was. Nothing of yours was changed."
                                  : L"Some of the old files could not be put back. They are in the update\\backup folder; extract the "
                                    L"release's zip over the game's folder to mend it.";
            text += L" What happened is in logs\\update.log.";
            Tell(text);
        }
        fs::remove(result, ec);
    }
    for (const char* name : {"new", "runner", "aside", "new.txt", "restart.txt", update::kZipName, "007Nightfire-XBERecomp.zip.part"})
        fs::remove_all(dir / name, ec);
    if (stuck.empty() && !fs::exists(journal, ec)) fs::remove_all(dir / "backup", ec);
    return true;
}

// runs work on a thread behind the page, which shows its progress; false when the player stopped it
bool Behind(Page& page, const std::function<void(std::atomic<bool>&, const std::function<void()>&)>& work,
            const std::function<void()>& shown) {
    std::atomic<bool> stop{false};
    g.done = false;
    g.picked = kLeave;
    HWND window = g.hwnd;
    std::thread worker([&] {
        work(stop, [window] { PostMessageW(window, kTold, 0, 0); });
        PostMessageW(window, kEnded, 0, 0);
    });
    MSG msg;
    for (bool ended = false; !ended && GetMessageW(&msg, nullptr, 0, 0) > 0;) {
        if (msg.hwnd == window && (msg.message == kTold || msg.message == kEnded)) {
            ended = msg.message == kEnded;
            shown();
            InvalidateRect(window, nullptr, FALSE);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (g.done && !stop) {
            stop = true;
            page.text = L"Stopping";
            InvalidateRect(window, nullptr, FALSE);
        }
    }
    worker.join();
    return !stop;
}

// downloads, checks and unpacks the release, then starts the install; false when the game goes on as it is
bool Install(const update::Release& r) {
    std::error_code ec;
    const fs::path dir = UpdateDir(), zip = dir / update::kZipName;
    const std::wstring version = Wide(r.version);
    fs::create_directories(dir, ec);
    if (fs::space(app::ExeDir(), ec).available < r.size * 4 + (512ull << 20) && !ec) {
        Tell(L"The update needs about " + Mb(r.size * 4) + L" MB free on the game's drive. The game starts as it is.");
        return false;
    }
    LOGR("Update: downloading %s", r.version.c_str());
    Page page{L"Updating to Enhanced " + version, L"Downloading from GitHub", {}, {L"Cancel"}, true};
    Put(page);
    std::atomic<uint64_t> done{0};
    std::wstring why;
    bool kept = Behind(page, [&](std::atomic<bool>& stop, const std::function<void()>& tell) {
        std::atomic<bool> finished{false};
        std::thread ticks([&] {
            while (!finished) {
                tell();
                Sleep(100);
            }
        });
        why = update::Download(r, zip, done, stop);
        finished = true;
        ticks.join();
    }, [&] {
        g.part = float(double(done) / double(r.size));
        g.left = Mb(done) + L" of " + Mb(r.size) + L" MB";
    });
    if (!kept || !why.empty()) {
        fs::remove_all(dir, ec);
        if (kept) Tell(L"The update could not be downloaded. " + why + L"\n\nThe game starts as it is, and the next start offers it again.");
        return false;
    }

    page.text = L"Unpacking";
    g.part = 0;
    g.left.clear();
    std::mutex lock;
    float part = 0;
    std::wstring failed;
    bool ok = false;
    kept = Behind(page, [&](std::atomic<bool>& stop, const std::function<void()>& tell) {
        Tool tool;
        std::wstring command = Helper(Python(), Tools() / "setup" / "update.py",
                                      L"stage " + Quote(zip) + L" " + Wide(r.sha256) + L" " + std::to_wstring(r.size));
        if (!tool.Start(command)) return;
        std::atomic<bool> finished{false};
        std::thread watch([&] {
            while (!finished && !stop) Sleep(50);
            if (stop) tool.Stop();
        });
        ok = tool.Read([&](const std::string& line) {
            std::lock_guard hold(lock);
            if (line.starts_with("@at\t")) part = float(std::atof(line.c_str() + 4));
            else if (line.starts_with("@failed\t")) failed = Wide(line.substr(8));
            tell();
        });
        finished = true;
        watch.join();
    }, [&] {
        std::lock_guard hold(lock);
        g.part = part;
    });
    if (!kept || !ok) {
        fs::remove_all(dir, ec);
        if (kept) Tell(L"The update could not be unpacked. " + (failed.empty() ? L"What went wrong is in logs\\update.log." : failed) +
                       L"\n\nNothing was changed. The game starts as it is.");
        return false;
    }

    // what installs it runs from a copy, so that nothing of the release is in use as it is replaced
    fs::remove_all(Runner(), ec);
    fs::create_directories(Runner(), ec);
    for (auto& e : fs::directory_iterator(Python().parent_path(), ec))
        if (e.is_regular_file(ec)) fs::copy_file(e.path(), Runner() / e.path().filename(), fs::copy_options::overwrite_existing, ec);
    fs::copy_file(Tools() / "setup" / "update.py", Runner() / "update.py", fs::copy_options::overwrite_existing, ec);
    std::ofstream(dir / "restart.txt", std::ios::binary) << Utf8(Arguments());
    std::wstring command = Helper(Runner() / "python.exe", Runner() / "update.py",
                                  L"install --dir " + Quote(app::ExeDir()) + L" --wait " + std::to_wstring(GetCurrentProcessId()) +
                                      L" --version " + version + L" --current " + Wide(kEnhancedVersion));
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    bool started = false;
    for (DWORD flags : {DWORD(CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB), DWORD(CREATE_NO_WINDOW)}) {
        std::wstring line = command;
        if ((started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags, nullptr, app::ExeDir().c_str(), &si, &pi))) break;
    }
    if (!started) {
        LOGE("Update: could not start %ls (%lu)", command.c_str(), GetLastError());
        fs::remove_all(dir, ec);
        Tell(L"The update could not be started. Nothing was changed. The game starts as it is.");
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    LOGR("Update: %s is unpacked, the game closes for its install", r.version.c_str());
    return true;
}

}  // namespace

bool OfferUpdate() {
    if (!Here()) return true;
    if (!Finish()) return false;
    if (!game::Opt().check_updates) return true;
    const fs::path skipped = app::ExeDir() / "resources" / "update_skipped.txt";
    std::optional<update::Release> newer = update::Newer();
    if (!newer || Value(skipped, "version") == newer->version) return true;
    const std::wstring heading = L"Enhanced " + Wide(newer->version) + L" is out. You have " + Wide(kEnhancedVersion) + L".";
    std::error_code ec;
    auto skip = [&] {
        fs::create_directories(skipped.parent_path(), ec);
        std::ofstream(skipped, std::ios::binary) << "version=" << newer->version << "\n";
    };
    if (!newer->installable) {  // a release made without update.txt: only its page
        Page page{heading,
                  L"Download opens its page on GitHub, with what is new, and closes the game. Extract the new zip over this folder: your "
                  L"saves, settings and extras stay.",
                  {}, {L"Download", L"Not now", L"Skip this version"}};
        page.y = 2;
        int pick = Show(page);
        Close();
        if (pick == 2) skip();
        if (pick != 0) return true;
        ShellExecuteW(nullptr, L"open", update::kPage, nullptr, nullptr, SW_SHOWNORMAL);
        return false;
    }
    // short: what is new is on the release's page
    Page page{heading, L"Your saves and settings are kept.", {},
              {L"See what's new (X)", L"Update now, " + Mb(newer->size) + L" MB (A)", L"Later (B)", L"Skip this version (Y)"}};
    page.x = 0;
    page.y = 3;
    page.main = 1;
    page.wide = 600;
    int pick;
    while ((pick = Show(page)) == 0) ShellExecuteW(nullptr, L"open", update::PageOf(newer->version).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (pick == 3) skip();
    bool installing = pick == 1 && Install(*newer);
    Close();
    return !installing;
}

bool AskForGame() {
    if (!Here()) return false;
    const fs::path assets = app::ExeDir() / "assets";
    Page page{L"Where is your Xbox version of Nightfire?",
              L"The game is made from your own copy: its disc image (.iso), or the folder that has default.xbe in it. It is put in "
              L"the assets folder beside nightfire.exe.",
              {}, {L"Disc image...", L"Folder...", L"Exit"}};
    for (;;) {
        int pick = Show(page);
        if (pick != 0 && pick != 1) {
            Close();
            return false;
        }
        fs::path path = Browse(pick == 1, L"The Xbox version of Nightfire");
        if (path.empty()) continue;
        std::error_code ec;
        fs::create_directories(assets, ec);
        if (pick == 1) {
            if (!fs::exists(path / "default.xbe", ec)) {
                Tell(L"There is no default.xbe in that folder.");
                continue;
            }
            if (Copy((path / "*").wstring(), assets)) break;
            fs::remove(assets / "default.xbe", ec);  // cut short: the rest is not there, so this is asked again
            continue;
        }
        std::vector<uint8_t> xbe;
        std::string error;
        bool good = false;
        {
            kernel::Disc disc;
            good = disc.Open(path, error) && disc.Load("default.xbe", xbe) && disc.Find("eurocom\\filesys.d00");
        }
        if (!good) {
            Tell(L"That is not a disc image of the Xbox version of Nightfire.");
            continue;
        }
        // on the same drive it takes no more space: a second name for the same file
        fs::path to = assets / path.filename();
        if (fs::exists(to, ec) || CreateHardLinkW(to.c_str(), path.c_str(), nullptr) || Copy(path.wstring(), to)) break;
    }
    Close();
    return true;
}

void Ask() {
    std::error_code ec;
    if (!Here()) return;
    OneAtATime one;
    if (!one) return;  // the other copy asks, or makes them now
    fs::remove(app::ExeDir() / "nightfire.exe.old", ec);  // the one that ran while the setup gave it the game's icon
    if ((fs::exists(Answers(), ec) && !OnCommandLine(L"--setup"))) {
        // a player set up before RetroWars could be made, or who has not been asked yet: asked once, and made if they have it
        if (!Value(DoneList(), "retrowars").empty() || !Value(Answers(), "retrowars_asked").empty()) return;
        const bool there = HasRetroWars();  // there before: the setup offered it, and the player's answer stands
        const bool has = !there && AskForRetroWars();
        Close();
        std::string parts = Value(Answers(), "parts");
        if (has && parts.find("retrowars") == std::string::npos) parts += " retrowars";
        const std::string pc = Value(Answers(), "pc");
        std::ofstream(Answers(), std::ios::binary) << "pc=" << pc << "\nparts=" << parts << "\nretrowars_asked=1\n";
        if (has) std::ofstream(DoneList(), std::ios::binary | std::ios::app) << "asked=1\n";
        LOGR("Setup: asked for RetroWars, %s", has ? "making it" : "not there");
        return;
    }
    game::Options& opt = game::Opt();
    bool fresh = !fs::exists(app::ExeDir() / app::kGame.settings, ec);
    bool extras = true, pc = true, maps = true, retrowars = true, hd = true, blood = fresh || opt.blood, edges = fresh || opt.msaa == 8;
    fs::path disc = AskForPcVersion();
    AskForRetroWars();
    Page page{L"What do you want to add?",
              L"All of it is made on this PC from your own games, once. The times go from a fast PC to a slow one. You can stop at any time and carry on at the next start, and "
              L"setup.bat asks again later.",
              {{L"Extras from the Xbox version",
                L"The FAMAS, sharper muzzle flashes, pictures for the dossier and the mission characters, the weapon wheel's icons and the game's icon.", &extras, 2, 5}},
              {L"Start", L"Skip for now"}};
    page.times = true;
    if (!disc.empty()) {
        page.checks.push_back({L"The PC version's characters, guns and sounds", L"Q and Zoe, the P90, the silenced MAC-10, the minigun and the P99.", &pc, 4, 15});
        page.checks.push_back({L"The PC version's twelve maps", L"For multiplayer, with computer players.", &maps, 15, 60});
    }
    const bool has_retrowars = HasRetroWars();
    if (has_retrowars)
        page.checks.push_back({L"RetroWars maps, fighters and weapons", L"Twelve more multiplayer maps, Sniper, Medic and Engineer, and fifteen weapons. Made from your RetroWar_Installer_Beta.exe, which is unpacked and not installed.", &retrowars, 15, 75});
    else page.note = L"For RetroWars content, put RetroWar_Installer_Beta.exe in assets and run setup.bat.";
    page.checks.push_back({L"HD textures", L"Four times as large, for the world, people and things; the menus keep the game's own. Takes 2 GB. How long is up to the graphics card.", &hd, 20, 180});
    page.checks.push_back({L"Blood", L"Can be changed in the game's settings, as can the next one.", &blood});
    page.checks.push_back({L"The smoothest edges", L"8x MSAA, for a good graphics card. Off, lighter antialiasing is used.", &edges});
    int pick = Show(page);
    Close();
    std::string parts;
    if (pick == 0) {
        if (extras) parts += " extras";
        if (pc && !disc.empty()) parts += " pc";
        if (maps && !disc.empty()) parts += " maps";
        if (retrowars && has_retrowars) parts += " retrowars";
        if (hd) parts += " hd";
        opt.blood = blood;
        if (edges) {
            opt.msaa = 8;
            opt.taa = opt.fsr = false;
        } else if (opt.msaa == 8) {
            opt.msaa = 0;
            opt.taa = true;
        }
        app::Save();
    }
    fs::create_directories(Answers().parent_path(), ec);
    std::ofstream(Answers(), std::ios::binary) << "pc=" << Utf8(disc.wstring()) << "\nparts=" << parts << "\nretrowars_asked=1\n";
    // so that this is made also when an earlier setup was finished
    if (!parts.empty()) std::ofstream(DoneList(), std::ios::binary | std::ios::app) << "asked=1\n";
    LOGR("Setup: asked for%s", parts.empty() ? " nothing" : parts.c_str());
}

namespace {

// the compile window's last page: the game waits for the player, and the compiler can go
bool Ready(const std::wstring& text, const Check& clean) {
    Page page{L"The game is ready.", text, {}, {L"Start", L"Exit"}, true, true};
    page.tick = clean;
    g.part = 1;
    bool start = Show(page) == 0;
    Close();
    return start;
}

}  // namespace

bool Make(bool compiled, uint64_t compiler_bytes, const std::function<void()>& delete_compiler) {
    if (!Here()) return true;
    bool clean = false;
    Check tick;
    if (compiler_bytes) tick = {L"Delete the compiler files, " + std::to_wstring(compiler_bytes >> 20) + L" MB", L"", &clean};
    auto end = [&](bool start) {
        if (clean) delete_compiler();
        return start;
    };
    std::string parts = Value(Answers(), "parts"), pc = Value(Answers(), "pc");
    if (parts.empty() || (Value(DoneList(), "finished") == Build() && Value(DoneList(), "asked").empty()))
        return end(!compiled || Ready(L"Its code is compiled.", tick));
    std::wstring arguments = L"--parts" + Wide(parts);
    if (!pc.empty()) arguments += L" --pc " + Quote(Wide(pc));
    // a second copy started meanwhile only plays: two setups in a folder would delete each other's work
    OneAtATime one;
    if (!one) {
        LOGR("Setup: another copy is making the extras");
        return end(true);
    }
    Tool tool;
    if (!tool.Start(Command(arguments))) return true;

    Page page{L"Making the extras from your games", L"Starting", {}, {L"Play now, finish later"}, true};
    page.tick = tick;
    struct Said {
        std::mutex lock;
        std::wstring title = L"Starting", left;
        float part = 0;
        std::wstring failed, stop;
    } said;
    Put(page);
    HWND window = g.hwnd;
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // no sleep while it works
    std::thread reader([&] {
        bool ok = tool.Read([&](const std::string& line) {
            std::vector<std::string> words;
            for (size_t at = 0, end; at <= line.size(); at = end + 1) {
                end = std::min(line.find('\t', at), line.size());
                words.push_back(line.substr(at, end - at));
            }
            std::lock_guard hold(said.lock);
            if (words[0] == "@at" && words.size() == 4) {
                said.part = float(std::atof(words[1].c_str()));
                int minutes = std::max(int(std::atof(words[2].c_str()) + 0.5), 1);
                said.left = minutes < 60 ? L"About " + std::to_wstring(minutes) + (minutes == 1 ? L" minute left" : L" minutes left")
                                         : L"About " + std::to_wstring(minutes / 60) + L" h " + std::to_wstring(minutes % 60) + L" min left";
                said.title = Wide(words[3]);
            } else if (words[0] == "@failed" && words.size() == 2) said.failed += L"\n- " + Wide(words[1]);
            else if (words[0] == "@stop" && words.size() == 2) said.stop = Wide(words[1]);
            PostMessageW(window, kTold, 0, 0);
        });
        PostMessageW(window, kEnded, ok, 0);
    });
    bool ended = false, ok = false;
    MSG msg;
    while (!ended && !g.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == window && (msg.message == kTold || msg.message == kEnded)) {
            std::lock_guard hold(said.lock);
            page.text = said.title;
            g.part = said.part;
            g.left = said.left;
            InvalidateRect(window, nullptr, FALSE);
            if (msg.message == kEnded) ended = true, ok = msg.wParam != 0;
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    bool leave = !ended && g.picked == kLeave;
    if (!ended) tool.Stop();
    reader.join();
    SetThreadExecutionState(ES_CONTINUOUS);
    if (ended) {
        LOGR("Setup: ended%s%ls", ok ? "" : ", not well", said.failed.c_str());
        if (!said.stop.empty()) Tell(said.stop + L"\n\nThe game starts without the extras. The next start tries again.");
        else if (!said.failed.empty())
            Tell(L"These could not be made:\n" + said.failed + L"\n\nThe game runs without them. What went wrong is in logs\\setup.log, and "
                 L"setup.bat tries again.");
        else if (!ok) Tell(L"The setup stopped before its end. What went wrong is in logs\\setup.log. The next start tries again.");
    }
    if (ended) return end(Ready(L"What you picked is made.", tick));
    Close();
    return end(!leave);
}

}  // namespace setup
