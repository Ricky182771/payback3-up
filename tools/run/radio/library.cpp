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

ScanIssue folder_issue(const std::error_code& error) {
    if (error == std::errc::no_such_file_or_directory) return ScanIssue::missing_folder;
    if (error == std::errc::not_a_directory) return ScanIssue::not_directory;
    return ScanIssue::unreadable_folder;
}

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
        if (!entry.info.frames || format < 0 || format > static_cast<int>(Format::unknown)) continue;
        entry.info.format = static_cast<Format>(format);
        try { cache_.emplace(from_utf8(path), entry); }
        catch (const fs::filesystem_error&) {}
    }
}

Library Scanner::scan(const Settings& settings, const std::map<fs::path, Stamp>& failed, std::stop_token stop,
                      ScanScope scope, const ReportIssue& report) {
    std::map<fs::path, Entry> next;
    auto scan_folder = [&](int index, fs::path root, std::string name, bool recursive) {
        const auto reject = [&](const fs::path& path, ScanIssue issue) {
            if (report && !stop.stop_requested()) report(index, path, issue);
        };
        Playlist list;
        list.name = std::move(name);
        if (root.empty()) {
            reject(root, ScanIssue::missing_folder);
            return list;
        }
        std::error_code ec;
        auto absolute = fs::absolute(root, ec).lexically_normal();
        if (ec) {
            reject(root, folder_issue(ec));
            return list;
        }
        root = std::move(absolute);
        if (list.name.empty()) list.name = utf8(root.filename().empty() ? root.parent_path().filename() : root.filename());
        std::vector<fs::path> directories{root};
        while (!directories.empty() && !stop.stop_requested()) {
            const auto dir = std::move(directories.back());
            directories.pop_back();
            std::error_code iteration;
            fs::directory_iterator it(dir, iteration), end;
            if (!iteration && dir == root) list.accessible = true;
            for (; !iteration && it != end && !stop.stop_requested(); it.increment(iteration)) {
                const auto& path = it->path();
                const auto status = it->symlink_status(ec);
                const bool linked = !ec && link(*it, status, ec);
                if (ec) {
                    reject(path, ScanIssue::unreadable_file);
                    continue;
                }
                if (linked) {
                    reject(path, ScanIssue::link_skipped);
                    continue;
                }
                if (fs::is_directory(status) && recursive) directories.push_back(path);
                if (!regular(status.type())) continue;
                const Format format = format_for(path);
                if (format == Format::unknown) {
                    reject(path, ScanIssue::unsupported_format);
                    continue;
                }
                const auto size = it->file_size(ec);
                const auto date = ec ? fs::file_time_type{} : it->last_write_time(ec);
                if (ec) {
                    reject(path, ScanIssue::unreadable_file);
                    continue;
                }
                if (!size) {
                    reject(path, ScanIssue::empty_file);
                    continue;
                }
                const Stamp stamp{size, static_cast<int64_t>(date.time_since_epoch().count())};
                if (auto bad = failed.find(path); bad != failed.end() && bad->second == stamp) {
                    reject(path, ScanIssue::playback_failed);
                    continue;
                }
                auto current = next.find(path);
                if (current == next.end()) {
                    Entry entry{stamp, {}};
                    auto old = cache_.find(path);
                    if (old != cache_.end() && old->second.stamp == stamp && old->second.info.frames)
                        entry.info = old->second.info;
                    else
                        entry.info = inspect(path, format, entry.readable, stop);
                    current = next.emplace(path, std::move(entry)).first;
                }
                const auto& entry = current->second;
                if (entry.info.frames) list.tracks.push_back({path, stamp, entry.info});
                else reject(path, entry.readable ? ScanIssue::invalid_audio : ScanIssue::unreadable_file);
            }
            if (iteration) reject(dir, folder_issue(iteration));
        }
        std::sort(list.tracks.begin(), list.tracks.end(), [](const Track& a, const Track& b) {
            const auto ak = utf8(a.path.filename()), bk = utf8(b.path.filename());
            const int cmp = SDL_strcasecmp(ak.c_str(), bk.c_str());
            return cmp ? cmp < 0 : a.path < b.path;
        });
        return list;
    };

    Library library;
    if (scope != ScanScope::stations) {
        const char* music = settings.folder.empty() ? SDL_GetUserFolder(SDL_FOLDER_MUSIC) : nullptr;
        const fs::path local = music ? from_utf8(music) : folder_path(settings.folder);
        library.local = scan_folder(-1, local, {}, settings.recursive);
        if (settings.shuffle) {
            // Orden estable al reiniciar, para que «anterior» y la posición guardada mantengan su sentido.
            std::mt19937 random(0x77542u);
            std::shuffle(library.local.tracks.begin(), library.local.tracks.end(), random);
        }
    }
    for (size_t i = 0; scope != ScanScope::local && i < settings.station_folders.size() && !stop.stop_requested(); ++i) {
        const std::string name = i < settings.station_names.size() ? settings.station_names[i] : "";
        auto station = scan_folder(static_cast<int>(i), folder_path(settings.station_folders[i]), name, true);
        uint64_t end = 0;
        for (const auto& track : station.tracks) station.ends.push_back(end += track.info.frames);
        library.stations.push_back(std::move(station));
    }
    if (!stop.stop_requested() && !cache_path_.empty()) {
        std::ostringstream out;
        out << cache_version << '\n';
        for (const auto& [path, entry] : next) {
            if (entry.info.frames)
                out << std::quoted(utf8(path)) << ' ' << entry.stamp.size << ' ' << entry.stamp.modified << ' '
                    << static_cast<int>(entry.info.format) << ' ' << entry.info.frames << ' ' << std::quoted(entry.info.label) << '\n';
        }
        if (auto text = std::move(out).str(); text != cached_text_) {
            cached_text_ = std::move(text);
            store_file(cache_path_, cached_text_);
        }
        cache_ = std::move(next);
    }
    return library;
}

}  // namespace host::radio
