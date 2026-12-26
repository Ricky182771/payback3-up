#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <stop_token>

namespace host::radio {

inline constexpr int sample_rate = 48000;

enum class Format { mp3, wav, flac, vorbis, opus, unknown };

struct TrackInfo {
    Format format = Format::unknown;
    uint64_t frames = 0;  // duración a 48 kHz
    std::string label;
};

Format format_for(const std::filesystem::path& path);
TrackInfo inspect(const std::filesystem::path& path, Format format, bool& readable, std::stop_token stop);
std::string utf8(const std::filesystem::path& path);

struct DecodeGuard {
    const std::atomic<uint32_t>* generation = nullptr;
    uint32_t expected = 0;
    std::stop_token stop;
    bool cancelled() const {
        return stop.stop_requested() || (generation && generation->load(std::memory_order_relaxed) != expected);
    }
};

class Decoder {
public:
    Decoder(const std::filesystem::path& path, Format format, uint64_t start, DecodeGuard guard = {});
    ~Decoder();
    // Devuelve cuadros estéreo intercalados a 48 kHz. Cero señala el final o un error.
    size_t read(std::span<int16_t> output);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace host::radio
