#include "Platform.h"

#include <SDL.h>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <SDL_syswm.h>

namespace {

std::string wideToUtf8(const wchar_t* w) {
    if (!w || !*w) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(static_cast<size_t>(n - 1)); // убрать завершающий NUL
    return s;
}

HWND windowHandle(SDL_Window* window) {
    if (!window) return nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS)
        return info.info.win.window;
    return nullptr;
}

} // namespace

namespace platform {

std::string openFileDialog(SDL_Window* owner, FileKind kind) {
    static wchar_t fileBuf[4096];
    fileBuf[0] = L'\0';

    // Строки фильтра: пары "описание\0маска\0", завершаются двойным \0
    static const wchar_t kRomFilter[] =
        L"NES ROM (*.nes)\0*.nes\0All files (*.*)\0*.*\0";
    static const wchar_t kImgFilter[] =
        L"Images (*.png;*.jpg;*.jpeg)\0*.png;*.jpg;*.jpeg\0All files (*.*)\0*.*\0";

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = windowHandle(owner);
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(fileBuf) / sizeof(fileBuf[0]));
    ofn.lpstrFilter = (kind == FileKind::Rom) ? kRomFilter : kImgFilter;
    ofn.nFilterIndex = 1;
    ofn.lpstrTitle = (kind == FileKind::Rom) ? L"Select NES game (.nes)" : L"Select cover image";
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;

    if (!GetOpenFileNameW(&ofn)) return std::string(); // отмена или ошибка
    return wideToUtf8(fileBuf);
}

std::vector<std::string> commandLineArgs(int argc, char** argv) {
    (void)argc;
    (void)argv;
    std::vector<std::string> out;
    int n = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n);
    if (wargv) {
        for (int i = 0; i < n; i++) out.push_back(wideToUtf8(wargv[i]));
        LocalFree(wargv);
    }
    return out;
}

} // namespace platform

#else // ---- не Windows: диалога нет, аргументы берутся как есть ----

namespace platform {

std::string openFileDialog(SDL_Window*, FileKind) {
    SDL_Log("Нативный диалог выбора файла реализован только для Windows");
    return std::string();
}

std::vector<std::string> commandLineArgs(int argc, char** argv) {
    std::vector<std::string> out;
    for (int i = 0; i < argc; i++) out.push_back(argv[i]);
    return out;
}

} // namespace platform

#endif
