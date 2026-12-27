#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <numbers>
#include <thread>

#include "app/app.h"
#include "common/loading_circle.h"

// The game draws nothing while it loads, so the circle has a small window of its own over the game's, and a thread that
// draws it. It shows only while the game's window is the one in front.
namespace {

constexpr float kSize = 1 / 44.0f;    // of the window's height, across
constexpr float kMargin = 1 / 22.0f;  // from the window's right and bottom edges
constexpr int kSmallest = 14;
constexpr float kWidth = 0.11f;  // the line's, of the circle's size
constexpr float kLight = 0.8f;   // at its head, from where it fades out all the way round
constexpr float kTurnSeconds = 1.1f;
constexpr DWORD kStepMs = 15;
constexpr ULONGLONG kLongestMs = 180000;  // however the game goes on
constexpr int kSwaps = 1;                 // the picture's own frame has to be on the window first

std::atomic<bool> g_loading{false};
std::atomic<bool> g_drawn{false};
int g_swaps = 0;

// white, premultiplied; turned: how far round its head is, of 1
void Draw(uint32_t* pixels, int size, float turned) {
    float middle = size / 2.0f, half = std::max(size * kWidth / 2, 0.75f), radius = middle - half - 0.5f;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            float dx = x + 0.5f - middle, dy = y + 0.5f - middle;
            float covered = std::clamp(half + 0.5f - std::abs(std::hypot(dx, dy) - radius), 0.0f, 1.0f);
            float behind = turned - std::atan2(dy, dx) / (2 * std::numbers::pi_v<float>);
            behind -= std::floor(behind);
            uint32_t light = uint32_t(covered * kLight * (1 - behind) * 255 + 0.5f);
            pixels[y * size + x] = light * 0x01010101u;
        }
}

void Turn(HWND game) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.lpszClassName = L"007NightfireLoading";
    RegisterClassExW(&wc);
    HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                                  wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!window) return;
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = nullptr;
    HGDIOBJ before = nullptr;
    void* bits = nullptr;
    int size = 0;
    bool shown = false;
    ULONGLONG start = GetTickCount64();
    while (g_loading && GetTickCount64() - start < kLongestMs) {
        for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&msg);
        RECT r{};
        bool front = IsWindowVisible(game) && !IsIconic(game) && GetForegroundWindow() == game && GetClientRect(game, &r) && r.bottom > 0;
        if (front) {
            int wanted = std::max(int(std::lround(r.bottom * kSize)), kSmallest), margin = int(std::lround(r.bottom * kMargin));
            if (wanted != size) {
                if (bitmap) DeleteObject(SelectObject(dc, before));
                size = wanted;
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB};
                bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (!bitmap) break;
                before = SelectObject(dc, bitmap);
            }
            Draw(static_cast<uint32_t*>(bits), size, (GetTickCount64() - start) / (kTurnSeconds * 1000));
            GdiFlush();
            POINT at{r.right - margin - size, r.bottom - margin - size}, origin{0, 0};
            ClientToScreen(game, &at);
            SIZE across{size, size};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(window, screen, &at, &across, dc, &origin, 0, &blend, ULW_ALPHA);
        }
        if (front != shown) ShowWindow(window, front ? SW_SHOWNOACTIVATE : SW_HIDE);
        shown = front;
        Sleep(kStepMs);
    }
    DestroyWindow(window);
    if (bitmap) DeleteObject(SelectObject(dc, before));
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

}  // namespace

void game::StartLoadingCircle(void* hwnd) {
    // started by the other image, it takes the place of a window that is up
    if (app::HandingOver() || std::wcsstr(GetCommandLineW(), L"--relaunched")) return;
    g_loading = true;
    std::thread(Turn, static_cast<HWND>(hwnd)).detach();
}

void game::HandoverCircle(void* hwnd) {
    if (!hwnd || g_loading.exchange(true)) return;
    std::thread(Turn, static_cast<HWND>(hwnd)).detach();
}

void game::FirstPictureDrawn() { g_drawn = true; }

void game::LoadingCircleSwap() {
    if (g_loading && g_drawn && g_swaps++ >= kSwaps) g_loading = false;
}
