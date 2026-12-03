#pragma once
#include <string>
#include <vector>

struct SDL_Window;

// Платформенные функции (нативные диалоги, UTF-8 аргументы командной строки)
namespace platform {

enum class FileKind { Rom, Image };

// Windows: синхронный диалог GetOpenFileNameW. Возвращает путь в UTF-8 или пустую строку.
// Android: диалог АСИНХРОННЫЙ. Функция сразу возвращает пустую строку и открывает системный
//          выбор файла; результат придёт позже и будет доступен через pollPickResult().
// Остальные ОС: диалога нет, возвращает пустую строку.
std::string openFileDialog(SDL_Window* owner, FileKind kind);

// Контекст для асинхронного выбора файла (например, индекс игры, которой меняют обложку).
// Запоминается и возвращается в PickResult::tag. На Windows и других ОС ничего не делает.
void setPickTag(int tag);

struct PickResult {
    FileKind    kind = FileKind::Rom;
    std::string path;      // путь к копии файла во внутренней папке приложения (UTF-8)
    int         tag  = -1; // значение, переданное в setPickTag перед открытием диалога
};

// Забирает готовый результат асинхронного выбора файла. Вызывать каждый кадр из главного потока.
// На Windows и других ОС всегда возвращает false.
bool pollPickResult(PickResult& out);

// Аргументы командной строки в UTF-8 (на Windows через CommandLineToArgvW)
std::vector<std::string> commandLineArgs(int argc, char** argv);

} // namespace platform
