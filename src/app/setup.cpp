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
    std::vector<std::wstring> buttons;  // left to right; the first is Enter's
    bool bar = false, ready = false, times = false;  // ready: nothing is left to wait for
    Check tick{};  // one beside the buttons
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
    else if (key == VK_RETURN) Press(g.keys && g.focus >= first ? g.focus : first);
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

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: Paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_KEYDOWN: Key(wp); return 0;
        case WM_TIMER: Light(); return 0;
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
    HDC dc = GetDC(g.hwnd);
    RECT r{0, 0, Px(kWide), Lay(dc, Px(kWide), false)};
    ReleaseDC(g.hwnd, dc);
    g.focus = g.boxes.size() - page.buttons.size();
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(g.hwnd, GWL_STYLE)), FALSE, 0, GetDpiForWindow(g.hwnd));
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(g.hwnd, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, SWP_NOZORDER);
    ShowWindow(g.hwnd, SW_SHOW);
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
fs::path Browse(bool folder, const wchar_t* title) {
    fs::path out;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
        dialog->SetTitle(title);
        COMDLG_FILTERSPEC kinds[] = {{L"Disc images (*.iso)", L"*.iso"}};
        if (!folder) dialog->SetFileTypes(1, kinds);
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

}  // namespace

void LookForUpdate() {
    if (Here() && game::Opt().check_updates) update::Look();
}

bool OfferUpdate() {
    if (!Here() || !game::Opt().check_updates) return true;
    const fs::path skipped = app::ExeDir() / "resources" / "update_skipped.txt";
    std::string newer = update::Newer();
    if (newer.empty() || Value(skipped, "version") == newer) return true;
    Page page{L"Enhanced " + Wide(newer) + L" is out. You have " + Wide(kEnhancedVersion) + L".",
              L"Download opens its page on GitHub, with what is new, and closes the game. Extract the new zip over this folder: your "
              L"saves, settings and extras stay.",
              {}, {L"Download", L"Not now", L"Skip this version"}};
    int pick = Show(page);
    Close();
    std::error_code ec;
    if (pick == 2) {
        fs::create_directories(skipped.parent_path(), ec);
        std::ofstream(skipped, std::ios::binary) << "version=" << newer << "\n";
    }
    if (pick != 0) return true;
    ShellExecuteW(nullptr, L"open", update::kPage, nullptr, nullptr, SW_SHOWNORMAL);
    return false;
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
            continue;
        }
        std::vector<uint8_t> xbe;
        std::string error;
        bool good = false;
        {
            kernel::Disc disc;
            good = disc.Open(path, error) && disc.Load("default.xbe", xbe);
        }
        if (!good) {
            Tell(L"That is not a disc image of an Xbox game.");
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
    fs::remove(app::ExeDir() / "nightfire.exe.old", ec);  // the one that ran while the setup gave it the game's icon
    if ((fs::exists(Answers(), ec) && !OnCommandLine(L"--setup"))) return;
    game::Options& opt = game::Opt();
    bool fresh = !fs::exists(app::ExeDir() / app::kGame.settings, ec);
    bool extras = true, pc = true, maps = true, hd = true, blood = fresh || opt.blood, edges = fresh || opt.msaa == 8;
    fs::path disc = AskForPcVersion();
    Page page{L"What do you want to add?",
              L"All of it is made on this PC from your own games, once. The times go from a fast PC to a slow one. You can stop at any time and carry on at the next start, and "
              L"setup.bat asks again later.",
              {{L"Extras from the Xbox version",
                L"The FAMAS, sharper muzzle flashes, pictures for the dossier, the weapon wheel's icons and the game's icon.", &extras, 2, 5}},
              {L"Start", L"Skip for now"}};
    page.times = true;
    if (!disc.empty()) {
        page.checks.push_back({L"The PC version's characters, guns and sounds", L"Q and Zoe, the P90, the silenced MAC-10, the minigun and the P99.", &pc, 1, 5});
        page.checks.push_back({L"The PC version's twelve maps", L"For multiplayer, with computer players.", &maps, 15, 60});
    }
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
    std::ofstream(Answers(), std::ios::binary) << "pc=" << Utf8(disc.wstring()) << "\nparts=" << parts << "\n";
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
