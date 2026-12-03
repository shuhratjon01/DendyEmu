#pragma once
#include <cstddef>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Texture;

struct GameEntry {
    std::string title;      // отображаемое название (UTF-8)
    std::string romPath;    // путь к .nes (UTF-8)
    std::string coverPath;  // путь к обложке или пусто

    // --- служебные поля (не сохраняются) ---
    bool         romMissing  = false;
    SDL_Texture* cover       = nullptr;
    int          coverW      = 0;
    int          coverH      = 0;
    bool         coverFailed = false;
};

// Библиотека игр: список записей + сохранение в library.json + текстуры обложек
class Library {
public:
    explicit Library(SDL_Renderer* renderer);
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    // Загружает library.json (если файла нет - библиотека пуста). false при ошибке разбора.
    bool load();
    // Сохраняет library.json. false при ошибке записи.
    bool save();

    // Добавляет игру. Возвращает индекс записи; added=false, если такая игра уже есть.
    int  addRom(const std::string& romPath, bool& added);
    void remove(size_t index);                                   // .nes с диска не удаляется
    void rename(size_t index, const std::string& title);
    void setCover(size_t index, const std::string& imagePath);

    size_t     size() const { return entries_.size(); }
    GameEntry& at(size_t i) { return entries_[i]; }

    // Текстура обложки (лениво загружается). nullptr - обложки нет или она не читается.
    SDL_Texture* coverTexture(size_t index);

    // Уничтожает текстуры, снятые с использования (вызывать после отрисовки кадра)
    void collectGarbage();

    bool fileExists(const std::string& utf8Path) const;
    const std::string& lastError() const { return lastError_; }

    // "Super_Mario_Bros (USA) [!]" -> "Super Mario Bros"
    static std::string cleanTitle(const std::string& stem);

private:
    void releaseLater(SDL_Texture*& tex);
    void releaseAllTextures();
    std::string findAutoCover(const std::string& romPathUtf8) const;

    SDL_Renderer*            renderer_ = nullptr;
    std::string              path_;
    std::string              lastError_;
    std::vector<GameEntry>   entries_;
    std::vector<SDL_Texture*> graveyard_;
};
