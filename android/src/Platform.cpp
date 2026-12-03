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

void setPickTag(int) {}

bool pollPickResult(PickResult&) { return false; }

} // namespace platform

#elif defined(__ANDROID__) // ---- Android: асинхронный выбор файла через JNI ----

#include <jni.h>

#include <atomic>
#include <deque>
#include <mutex>

namespace {

std::mutex                           g_mutex;
std::deque<platform::PickResult>     g_results;
std::atomic<int>                     g_pendingTag{-1};

} // namespace

// Вызывается из Java: DendyActivity.nativeOnFilePicked(int kind, String path)
extern "C" JNIEXPORT void JNICALL
Java_com_dendyemu_app_DendyActivity_nativeOnFilePicked(JNIEnv* env, jclass, jint kind, jstring jpath) {
    if (!jpath) return;
    const char* utf = env->GetStringUTFChars(jpath, nullptr);
    if (!utf) return;
    platform::PickResult r;
    r.kind = (kind == 0) ? platform::FileKind::Rom : platform::FileKind::Image;
    r.path = utf;
    r.tag = g_pendingTag.load();
    env->ReleaseStringUTFChars(jpath, utf);

    std::lock_guard<std::mutex> lock(g_mutex);
    g_results.push_back(std::move(r));
}

namespace platform {

std::string openFileDialog(SDL_Window*, FileKind kind) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) {
        SDL_Log("openFileDialog: нет JNI-окружения или Activity");
        return std::string();
    }
    jclass cls = env->GetObjectClass(activity);
    jmethodID mid = cls ? env->GetMethodID(cls, "pickFile", "(I)V") : nullptr;
    if (mid) {
        env->CallVoidMethod(activity, mid, static_cast<jint>(kind == FileKind::Rom ? 0 : 1));
    } else {
        SDL_Log("openFileDialog: метод pickFile не найден (используется ли DendyActivity?)");
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (cls) env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return std::string(); // результат придёт асинхронно
}

void setPickTag(int tag) { g_pendingTag.store(tag); }

bool pollPickResult(PickResult& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_results.empty()) return false;
    out = std::move(g_results.front());
    g_results.pop_front();
    return true;
}

std::vector<std::string> commandLineArgs(int argc, char** argv) {
    std::vector<std::string> out;
    for (int i = 0; i < argc; i++) out.push_back(argv[i]);
    return out;
}

} // namespace platform

#else // ---- не Windows и не Android: диалога нет, аргументы берутся как есть ----

namespace platform {

std::string openFileDialog(SDL_Window*, FileKind) {
    SDL_Log("Нативный диалог выбора файла реализован только для Windows");
    return std::string();
}

void setPickTag(int) {}

bool pollPickResult(PickResult&) { return false; }

std::vector<std::string> commandLineArgs(int argc, char** argv) {
    std::vector<std::string> out;
    for (int i = 0; i < argc; i++) out.push_back(argv[i]);
    return out;
}

} // namespace platform

#endif
