#pragma once
#include <windows.h>
#include <string>
#include <vector>

constexpr UINT mediaReady = WM_APP + 12;
struct MediaResult {
    unsigned version = 0;
    bool clipboard = false;
    bool historyEnabled = false;
    std::vector<std::wstring> texts;
    HBITMAP image = nullptr;
    ~MediaResult() { if (image) DeleteObject(image); }
};
void loadMedia(HWND window, unsigned version, std::wstring path);
