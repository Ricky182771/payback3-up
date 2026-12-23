#pragma once

#include "decoder.hpp"

#include <map>
#include <stop_token>
#include <vector>

namespace host::radio {

enum class Source { game, local, stations };
inline constexpr const char* source_names[] = {"juego", "local", "estaciones"};

struct Settings {
    Source source = Source::game;
    int volume = 100;
    std::string folder;
    bool recursive = true, shuffle = false;
    std::vector<std::string> station_folders, station_names;
};

inline constexpr size_t minimum_tracks = 5;

struct Stamp {
    uintmax_t size;
    int64_t modified;
    bool operator==(const Stamp&) const = default;
};

struct Track {
    std::filesystem::path path;
    Stamp stamp;
    TrackInfo info;
};

struct Playlist {
    std::string name;
    std::vector<Track> tracks;
    std::vector<uint64_t> ends;
    bool accessible = false;
};

struct Library {
    Playlist local;
    std::vector<Playlist> stations;
};

class Scanner {
public:
    explicit Scanner(std::filesystem::path cache);
    Library scan(const Settings& settings, const std::map<std::filesystem::path, Stamp>& failed,
                 std::stop_token stop);

private:
    struct Entry { Stamp stamp; TrackInfo info; };
    std::map<std::filesystem::path, Entry> cache_;
    std::filesystem::path cache_path_;
    std::string cached_text_;
};

std::filesystem::path from_utf8(const std::string& path);
void store_file(const std::filesystem::path& path, const std::string& contents);

}  // namespace host::radio
