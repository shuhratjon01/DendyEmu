#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Texture;

struct GameEntry {
    std::string title;
    std::string romPath;
    std::string coverPath;
    SDL_Texture* cover = nullptr;
    int         coverW = 0;
    int         coverH = 0;
    bool        coverFailed = false;
    bool        romMissing = false;
};

class Library {
public:
    explicit Library(SDL_Renderer* renderer);
    ~Library();

    bool load();
    bool save();
    const std::string& lastError() const;

    size_t size() const;
    GameEntry& at(size_t index);
    const GameEntry& at(size_t index) const;

    bool fileExists(const std::string& path) const;
    int addRom(const std::string& path, bool& added);
    void rename(size_t index, const std::string& newTitle);
    void remove(size_t index);
    void setCover(size_t index, const std::string& imagePath);

    SDL_Texture* coverTexture(size_t index);
    void collectGarbage();

private:
    static std::string cleanTitle(const std::string& raw);
    static std::string findAutoCover(const std::string& romPath);
    void releaseAllTextures();

    SDL_Renderer* renderer_ = nullptr;
    std::string path_;
    std::vector<GameEntry> entries_;
    std::string lastError_;
};