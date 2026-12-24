#include "library.hpp"

#include <SDL3/SDL.h>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>

namespace host::radio {
namespace fs = std::filesystem;
namespace {

constexpr int cache_version = 1;

fs::path folder_path(const std::string& value) {
    if (value.starts_with("~/") || value.starts_with("~\\")) {
        if (const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME)) return from_utf8(home) / from_utf8(value.substr(2));
    }
    return from_utf8(value);
}

bool regular(fs::file_type type) { return type == fs::file_type::regular; }

bool link([[maybe_unused]] const fs::directory_entry& item, fs::file_status status, [[maybe_unused]] std::error_code& ec) {
    if (fs::is_symlink(status)) return true;
#ifdef _WIN32
    // Las uniones de directorio también son puntos de reanálisis y pueden formar ciclos.
    const Uint32 attributes = GetFileAttributesW(item.path().c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        ec = std::error_code(GetLastError(), std::system_category());
        return true;
    }
    return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    return false;
#endif
}

}  // namespace

fs::path from_utf8(const std::string& path) {
    return fs::path(std::u8string(path.begin(), path.end()));
}

void store_file(const fs::path& path, const std::string& contents) {
    if (path.empty()) return;
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << contents;
        out.close();
        if (!out) return;
    }
    fs::rename(temporary, path, ec);
    if (ec) fs::remove(temporary, ec);
}

Scanner::Scanner(fs::path cache) : cache_path_(std::move(cache)) {
    if (cache_path_.empty()) return;
    std::ifstream in(cache_path_, std::ios::binary);
    int version;
    if (!(in >> version) || version != cache_version) return;
    std::string path;
    int format;
    Entry entry;
    while (in >> std::quoted(path) >> entry.stamp.size >> entry.stamp.modified >> format
              >> entry.info.frames >> std::quoted(entry.info.label)) {
        if (format < 0 || format > static_cast<int>(Format::unknown)) continue;
        entry.info.format = static_cast<Format>(format);
        try { cache_.emplace(from_utf8(path), entry); }
        catch (const fs::filesystem_error&) {}
    }
}

Library Scanner::scan(const Settings& settings, const std::map<fs::path, Stamp>& failed, std::stop_token stop) {
    std::map<fs::path, Entry> next;
    auto scan_folder = [&](fs::path root, std::string name, bool recursive) {
        Playlist list;
        list.name = std::move(name);
        if (root.empty()) return list;
        std::error_code ec;
        root = fs::absolute(root, ec).lexically_normal();
        if (ec) return list;
        if (list.name.empty()) list.name = utf8(root.filename().empty() ? root.parent_path().filename() : root.filename());
        constexpr auto flags = fs::directory_options::skip_permission_denied;
        std::vector<fs::path> directories{root};
        while (!directories.empty() && !stop.stop_requested()) {
            const auto dir = std::move(directories.back());
            directories.pop_back();
            fs::directory_iterator it(dir, flags, ec), end;
            if (ec) continue;
            if (dir == root) list.accessible = fs::is_directory(root, ec) && !ec;
            for (; it != end && !stop.stop_requested(); it.increment(ec)) {
                if (ec) break;
                const auto status = it->symlink_status(ec);
                if (ec || link(*it, status, ec)) { ec.clear(); continue; }
                if (fs::is_directory(status) && recursive) directories.push_back(it->path());
                if (!regular(status.type())) continue;
                const Format format = format_for(it->path());
                if (format == Format::unknown) continue;
                const auto size = it->file_size(ec);
                if (ec) { ec.clear(); continue; }
                const auto date = it->last_write_time(ec);
                if (ec) { ec.clear(); continue; }
                const Stamp stamp{size, static_cast<int64_t>(date.time_since_epoch().count())};
                if (auto bad = failed.find(it->path()); bad != failed.end() && bad->second == stamp) continue;
                auto current = next.find(it->path());
                if (current == next.end()) {
                    TrackInfo info;
                    auto old = cache_.find(it->path());
                    if (old != cache_.end() && old->second.stamp == stamp) info = old->second.info;
                    else if (size) info = inspect(it->path(), format);
                    current = next.emplace(it->path(), Entry{stamp, std::move(info)}).first;
                }
                if (current->second.info.frames) list.tracks.push_back({it->path(), stamp, current->second.info});
            }
        }
        std::sort(list.tracks.begin(), list.tracks.end(), [](const Track& a, const Track& b) {
            const auto ak = utf8(a.path.filename()), bk = utf8(b.path.filename());
            const int cmp = SDL_strcasecmp(ak.c_str(), bk.c_str());
            return cmp ? cmp < 0 : a.path < b.path;
        });
        return list;
    };

    Library library;
    const char* music = settings.folder.empty() ? SDL_GetUserFolder(SDL_FOLDER_MUSIC) : nullptr;
    const fs::path local = music ? from_utf8(music) : folder_path(settings.folder);
    library.local = scan_folder(local, {}, settings.recursive);
    if (settings.shuffle) {
        // Orden estable al reiniciar, para que «anterior» y la posición guardada mantengan su sentido.
        std::mt19937 random(0x77542u);
        std::shuffle(library.local.tracks.begin(), library.local.tracks.end(), random);
    }
    for (size_t i = 0; i < settings.station_folders.size() && !stop.stop_requested(); ++i) {
        const std::string name = i < settings.station_names.size() ? settings.station_names[i] : "";
        auto station = scan_folder(folder_path(settings.station_folders[i]), name, true);
        uint64_t end = 0;
        for (const auto& track : station.tracks) station.ends.push_back(end += track.info.frames);
        library.stations.push_back(std::move(station));
    }
    if (!stop.stop_requested()) {
        std::ostringstream out;
        out << cache_version << '\n';
        for (const auto& [path, entry] : next)
            out << std::quoted(utf8(path)) << ' ' << entry.stamp.size << ' ' << entry.stamp.modified << ' '
                << static_cast<int>(entry.info.format) << ' ' << entry.info.frames << ' ' << std::quoted(entry.info.label) << '\n';
        if (auto text = std::move(out).str(); text != cached_text_) {
            cached_text_ = std::move(text);
            store_file(cache_path_, cached_text_);
        }
        cache_ = std::move(next);
    }
    return library;
}

}  // namespace host::radio
