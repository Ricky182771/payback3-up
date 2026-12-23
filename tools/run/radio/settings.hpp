#pragma once

#include <string>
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

}  // namespace host::radio
