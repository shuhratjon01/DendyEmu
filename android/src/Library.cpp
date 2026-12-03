#include "Library.h"

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

    fs::path toPath(const std::string& utf8) { return fs::u8path(utf8); }
    std::string toUtf8(const fs::path& p) { return p.u8string(); }

    std::string lowerAscii(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    bool samePath(const std::string& a, const std::string& b) {
        std::error_code ec;
        fs::path pa = toPath(a), pb = toPath(b);
        if (fs::exists(pa, ec) && fs::exists(pb, ec)) {
            bool eq = fs::equivalent(pa, pb, ec);
            if (!ec) return eq;
        }
        return lowerAscii(a) == lowerAscii(b);
    }

// Уменьшение изображения усреднением блоков (чтобы большие обложки не раздували видеопамять)
    std::vector<unsigned char> downscale(const unsigned char* src, int sw, int sh, int dw, int dh) {
        std::vector<unsigned char> dst(static_cast<size_t>(dw) * dh * 4);
        for (int y = 0; y < dh; y++) {
            int sy0 = static_cast<int>(static_cast<long long>(y) * sh / dh);
            int sy1 = std::max(sy0 + 1, static_cast<int>(static_cast<long long>(y + 1) * sh / dh));
            for (int x = 0; x < dw; x++) {
                int sx0 = static_cast<int>(static_cast<long long>(x) * sw / dw);
                int sx1 = std::max(sx0 + 1, static_cast<int>(static_cast<long long>(x + 1) * sw / dw));
                unsigned long long acc[4] = {0, 0, 0, 0};
                unsigned long long cnt = 0;
                for (int yy = sy0; yy < sy1 && yy < sh; yy++) {
                    for (int xx = sx0; xx < sx1 && xx < sw; xx++) {
                        const unsigned char* p = src + (static_cast<size_t>(yy) * sw + xx) * 4;
                        acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; acc[3] += p[3];
                        cnt++;
                    }
                }
                if (cnt == 0) cnt = 1;
                unsigned char* o = &dst[(static_cast<size_t>(y) * dw + x) * 4];
                for (int c = 0; c < 4; c++) o[c] = static_cast<unsigned char>(acc[c] / cnt);
            }
        }
        return dst;
    }

// Загружает PNG/JPG (UTF-8 путь) в SDL_Texture
    SDL_Texture* loadCoverTexture(SDL_Renderer* renderer, const std::string& utf8Path, int& outW, int& outH) {
        std::ifstream f(toPath(utf8Path), std::ios::binary);
        if (!f) return nullptr;
        std::vector<unsigned char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.empty() || data.size() > 64u * 1024u * 1024u) return nullptr;

        int w = 0, h = 0, n = 0;
        unsigned char* pixels = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &w, &h, &n, 4);
        if (!pixels) return nullptr;

        const unsigned char* upload = pixels;
        std::vector<unsigned char> scaled;
        const int kMaxDim = 512;
        if (w > kMaxDim || h > kMaxDim) {
            double s = static_cast<double>(kMaxDim) / std::max(w, h);
            int dw = std::max(1, static_cast<int>(w * s));
            int dh = std::max(1, static_cast<int>(h * s));
            scaled = downscale(pixels, w, h, dw, dh);
            upload = scaled.data();
            w = dw;
            h = dh;
        }

        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1"); // обложки - с линейным сглаживанием
        SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // игра - чёткие пиксели

        if (tex) {
            SDL_UpdateTexture(tex, nullptr, upload, w * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            outW = w;
            outH = h;
        }
        stbi_image_free(pixels);
        return tex;
    }

} // namespace

// ---------------------------------------------------------------------------

Library::Library(SDL_Renderer* renderer) : renderer_(renderer) {
#ifdef __ANDROID__
    // Внутренняя папка приложения: туда же Java-часть копирует выбранные ROM и обложки
    if (const char* internal = SDL_AndroidGetInternalStoragePath()) {
        path_ = std::string(internal) + "/library.json";
        return;
    }
#endif
    if (char* base = SDL_GetBasePath()) {
        path_ = std::string(base) + "library.json";
        SDL_free(base);
    } else {
        path_ = "library.json";
    }
}

Library::~Library() {
    releaseAllTextures();
}

bool Library::fileExists(const std::string& utf8Path) const {
    std::error_code ec;
    return fs::is_regular_file(toPath(utf8Path), ec);
}

std::string Library::cleanTitle(const std::string& stem) {
    std::string out;
    int depth = 0;
    for (char c : stem) {
        if (c == '(' || c == '[') { depth++; continue; }
        if (c == ')' || c == ']') { if (depth > 0) depth--; continue; }
        if (depth > 0) continue;
        out += (c == '_') ? ' ' : c;
    }
    // схлопнуть пробелы и обрезать края
    std::string res;
    bool prevSpace = true;
    for (char c : out) {
        bool sp = (c == ' ' || c == '\t');
        if (sp) {
            if (!prevSpace) res += ' ';
            prevSpace = true;
        } else {
            res += c;
            prevSpace = false;
        }
    }
    while (!res.empty() && res.back() == ' ') res.pop_back();
    if (res.empty()) {
        std::string orig = stem;
        for (char& c : orig) if (c == '_') c = ' ';
        return orig.empty() ? std::string("Game") : orig;
    }
    return res;
}

std::string Library::findAutoCover(const std::string& romPathUtf8) {
    static const char* kExts[] = {".png", ".jpg", ".jpeg", ".PNG", ".JPG", ".JPEG"};
    fs::path rom = toPath(romPathUtf8);
    for (const char* ext : kExts) {
        fs::path c = rom;
        c.replace_extension(ext);
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) return toUtf8(c);
    }
    return std::string();
}

bool Library::load() {
    releaseAllTextures();
    entries_.clear();
    lastError_.clear();

    std::ifstream f(toPath(path_), std::ios::binary);
    if (!f) return true; // первого запуска ещё не было - библиотека пуста

    try {
        json j = json::parse(f);
        if (j.contains("games") && j["games"].is_array()) {
            for (const auto& g : j["games"]) {
                GameEntry e;
                e.romPath   = g.value("rom", "");
                e.coverPath = g.value("cover", "");
                e.title     = g.value("title", "");
                if (e.romPath.empty()) continue;
                if (e.title.empty()) e.title = cleanTitle(toUtf8(toPath(e.romPath).stem()));
                e.romMissing = !fileExists(e.romPath);
                entries_.push_back(std::move(e));
            }
        }
    } catch (const std::exception& ex) {
        lastError_ = std::string("Не удалось прочитать library.json: ") + ex.what();
        entries_.clear();
        return false;
    }
    return true;
}

bool Library::save() {
    json arr = json::array();
    for (const GameEntry& e : entries_) {
        json g;
        g["title"] = e.title;
        g["rom"]   = e.romPath;
        g["cover"] = e.coverPath;
        arr.push_back(std::move(g));
    }
    json root;
    root["version"] = 1;
    root["games"] = std::move(arr);

    std::string text;
    try {
        text = root.dump(2, ' ', false, json::error_handler_t::replace);
    } catch (const std::exception& ex) {
        lastError_ = std::string("Ошибка сериализации библиотеки: ") + ex.what();
        return false;
    }

    // Пишем во временный файл и заменяем основной - чтобы не потерять данные при сбое
    fs::path target = toPath(path_);
    fs::path tmp = toPath(path_ + ".tmp");
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (o) o.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!o) {
            lastError_ = "Не удалось записать library.json (нет прав на запись в папку программы?)";
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        std::ofstream o(target, std::ios::binary | std::ios::trunc);
        if (o) o.write(text.data(), static_cast<std::streamsize>(text.size()));
        bool ok = static_cast<bool>(o);
        o.close();
        fs::remove(tmp, ec);
        if (!ok) {
            lastError_ = "Не удалось записать library.json";
            return false;
        }
    }
    lastError_.clear();
    return true;
}

int Library::addRom(const std::string& romPath, bool& added) {
    std::error_code ec;
    fs::path abs = fs::absolute(toPath(romPath), ec);
    if (ec) abs = toPath(romPath);
    const std::string full = toUtf8(abs);

    for (size_t i = 0; i < entries_.size(); i++) {
        if (samePath(entries_[i].romPath, full)) {
            added = false;
            return static_cast<int>(i);
        }
    }

    GameEntry e;
    e.romPath    = full;
    e.title      = cleanTitle(toUtf8(abs.stem()));
    e.coverPath  = findAutoCover(full);
    e.romMissing = !fileExists(full);
    entries_.push_back(std::move(e));
    added = true;
    return static_cast<int>(entries_.size() - 1);
}

void Library::remove(size_t index) {
    if (index >= entries_.size()) return;
#ifdef __ANDROID__
    // ROM и обложки, скопированные в приватную папку приложения, удаляем вместе с записью
    if (const char* internal = SDL_AndroidGetInternalStoragePath()) {
        const std::string root = std::string(internal) + "/";
        std::error_code rmEc;
        for (const std::string* p : { &entries_[index].romPath, &entries_[index].coverPath }) {
            if (p->compare(0, root.size(), root) == 0 &&
                (p->find("/roms/") != std::string::npos || p->find("/covers/") != std::string::npos))
                fs::remove(toPath(*p), rmEc);
        }
    }
#endif
    if (entries_[index].cover) {
        SDL_DestroyTexture(entries_[index].cover);
        entries_[index].cover = nullptr;
    }
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
}

void Library::rename(size_t index, const std::string& title) {
    if (index >= entries_.size()) return;
    std::string t = title;
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
    size_t start = 0;
    while (start < t.size() && (t[start] == ' ' || t[start] == '\t')) start++;
    t = t.substr(start);
    if (t.empty()) return;
    entries_[index].title = t;
}

void Library::setCover(size_t index, const std::string& imagePath) {
    if (index >= entries_.size()) return;
    GameEntry& e = entries_[index];
    if (e.cover) {
        SDL_DestroyTexture(e.cover);
        e.cover = nullptr;
    }
    e.coverW = e.coverH = 0;
    e.coverFailed = false;
    e.coverPath = imagePath;
}

SDL_Texture* Library::coverTexture(size_t index) {
    if (index >= entries_.size()) return nullptr;
    GameEntry& e = entries_[index];
    if (e.cover) return e.cover;
    if (e.coverFailed || e.coverPath.empty()) return nullptr;
    e.cover = loadCoverTexture(renderer_, e.coverPath, e.coverW, e.coverH);
    if (!e.cover) e.coverFailed = true;
    return e.cover;
}

void Library::collectGarbage() {
    // Текстуры уничтожаются сразу в remove() и setCover().
}

void Library::releaseAllTextures() {
    for (GameEntry& e : entries_) {
        if (e.cover) {
            SDL_DestroyTexture(e.cover);
            e.cover = nullptr;
        }
    }
    collectGarbage();
}

const std::string& Library::lastError() const {
    return lastError_;
}

size_t Library::size() const {
    return entries_.size();
}

GameEntry& Library::at(size_t index) {
    return entries_.at(index);
}

const GameEntry& Library::at(size_t index) const {
    return entries_.at(index);
}