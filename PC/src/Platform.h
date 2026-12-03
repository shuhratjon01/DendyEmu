#pragma once
#include <string>
#include <vector>

struct SDL_Window;

// Платформенные функции (нативные диалоги Windows, UTF-8 аргументы командной строки)
namespace platform {

enum class FileKind { Rom, Image };

// Открывает нативный диалог выбора файла (Windows: GetOpenFileNameW).
// Возвращает путь в UTF-8 или пустую строку, если выбор отменён.
std::string openFileDialog(SDL_Window* owner, FileKind kind);

// Аргументы командной строки в UTF-8 (на Windows через CommandLineToArgvW)
std::vector<std::string> commandLineArgs(int argc, char** argv);

} // namespace platform
