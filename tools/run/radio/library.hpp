#pragma once

#include "decoder.hpp"
#include "settings.hpp"

#include <functional>
#include <map>
#include <stop_token>
#include <vector>

namespace host::radio {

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

    bool playable_station() const { return tracks.size() >= minimum_tracks; }
};

struct Library {
    Playlist local;
    std::vector<Playlist> stations;
};

enum class ScanScope { all, local, stations };
enum class ScanIssue {
    missing_folder, not_directory, unreadable_folder, unreadable_file, link_skipped,
    unsupported_format, empty_file, invalid_audio, playback_failed
};
// La biblioteca local usa el índice -1. Las estaciones conservan el índice de su carpeta en port.toml.
using ReportIssue = std::function<void(int index, const std::filesystem::path&, ScanIssue)>;

class Scanner {
public:
    explicit Scanner(std::filesystem::path cache);
    Library scan(const Settings& settings, const std::map<std::filesystem::path, Stamp>& failed,
                 std::stop_token stop, ScanScope scope = ScanScope::all, const ReportIssue& report = {});

private:
    struct Entry { Stamp stamp; TrackInfo info; bool readable = true; };
    std::map<std::filesystem::path, Entry> cache_;
    std::filesystem::path cache_path_;
    std::string cached_text_;
};

std::filesystem::path from_utf8(const std::string& path);
void store_file(const std::filesystem::path& path, const std::string& contents);

}  // namespace host::radio
