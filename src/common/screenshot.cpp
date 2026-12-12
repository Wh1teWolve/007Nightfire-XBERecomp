#include "common/screenshot.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <thread>
#include <utility>

#include "app/app.h"
#include "core/log.h"

using Microsoft::WRL::ComPtr;

namespace game {

namespace {

constexpr uint64_t kNoticeMs = 2000;
constexpr uint32_t kSourceBytes = 4;  // BGRA
constexpr uint32_t kFileBytes = 3;    // BGR: the frame's alpha means nothing in a picture

std::atomic<bool> g_requested{false};
std::atomic<uint64_t> g_saved_at{0};

// named by the time, numbered when one was already taken in that second
std::filesystem::path FileName(const std::filesystem::path& folder) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stem[64];
    swprintf(stem, std::size(stem), L"Nightfire %04u-%02u-%02u %02u-%02u-%02u", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond);
    std::filesystem::path path = folder / (std::wstring(stem) + L".png");
    std::error_code ec;
    for (int i = 2; std::filesystem::exists(path, ec); i++) {
        path = folder / (std::wstring(stem) + L" (" + std::to_wstring(i) + L").png");
    }
    return path;
}

std::vector<uint8_t> DropAlpha(const std::vector<uint8_t>& bgra) {
    std::vector<uint8_t> out(bgra.size() / kSourceBytes * kFileBytes);
    for (size_t i = 0, o = 0; o < out.size(); i += kSourceBytes, o += kFileBytes) {
        out[o] = bgra[i];
        out[o + 1] = bgra[i + 1];
        out[o + 2] = bgra[i + 2];
    }
    return out;
}

HRESULT WritePng(const std::filesystem::path& path, std::vector<uint8_t>& bgr, uint32_t w, uint32_t h) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (SUCCEEDED(hr)) hr = wic->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr)) hr = frame->WritePixels(h, w * kFileBytes, UINT(bgr.size()), bgr.data());
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    return hr;
}

void Write(const std::vector<uint8_t>& bgra, uint32_t w, uint32_t h) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::filesystem::path folder = app::ExeDir() / "Screenshots";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    std::filesystem::path path = FileName(folder);
    std::vector<uint8_t> bgr = DropAlpha(bgra);
    HRESULT hr = WritePng(path, bgr, w, h);
    if (SUCCEEDED(hr)) {
        LOGR("screenshot: %ux%u, %s", w, h, path.filename().string().c_str());
        g_saved_at = GetTickCount64();
    } else {
        LOGE("screenshot: not written (%08X)", unsigned(hr));
    }
    CoUninitialize();
}

}  // namespace

void RequestScreenshot() { g_requested = true; }

bool TakeScreenshotRequest() { return g_requested.load(std::memory_order_relaxed) && g_requested.exchange(false); }

void SaveScreenshot(std::vector<uint8_t> bgra, uint32_t w, uint32_t h) {
    std::thread([bgra = std::move(bgra), w, h] { Write(bgra, w, h); }).detach();
}

bool ScreenshotJustSaved() {
    uint64_t at = g_saved_at;
    return at && GetTickCount64() - at < kNoticeMs;
}

}  // namespace game
