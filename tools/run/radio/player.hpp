#pragma once

#include "library.hpp"

namespace host::radio {

enum class Command { next, previous, toggle };

void start(const Settings& settings, const std::filesystem::path& cache, const std::filesystem::path& state);
void stop();
void select(Source source, int volume);
void tick(bool running, bool vehicle);
void control(Command command);
struct Display {
    std::string station, track;
    bool off = false, indexing = false, empty = false;
};
Display display();
std::vector<std::string> station_status(bool spanish);

}  // namespace host::radio
