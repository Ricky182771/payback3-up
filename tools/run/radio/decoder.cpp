#include "decoder.hpp"

#include <SDL3/SDL.h>
#include <opusfile.h>
#include <vorbis/vorbisfile.h>
#include <taglib/fileref.h>
#include <taglib/mpegfile.h>
#include <taglib/mpegheader.h>
#include <taglib/mpegproperties.h>
#include <taglib/tag.h>
#include <taglib/tfilestream.h>
#include <taglib/xingheader.h>

#define DR_MP3_NO_STDIO
#define DR_FLAC_NO_STDIO
#define DR_WAV_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#define DR_FLAC_IMPLEMENTATION
#define DR_WAV_IMPLEMENTATION
#include "dr_mp3.h"
#include "dr_flac.h"
#include "dr_wav.h"

#include <algorithm>
#include <array>
#include <limits>

namespace host::radio {
namespace {

using File = std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)>;
using Stream = std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)>;
using namespace std::string_literals;

File open(const std::filesystem::path& path) {
    return File(SDL_IOFromFile(utf8(path).c_str(), "rb"), SDL_CloseIO);
}

struct Input {
    File file;
    DecodeGuard guard;
};

size_t read_bytes(void* input, void* dst, size_t bytes) {
    const auto& in = *static_cast<Input*>(input);
    return in.guard.cancelled() ? 0 : SDL_ReadIO(in.file.get(), dst, bytes);
}
Sint64 tell_bytes(void* input) {
    return SDL_TellIO(static_cast<Input*>(input)->file.get());
}
Sint64 seek_io(void* input, Sint64 offset, SDL_IOWhence whence) {
    const auto& in = *static_cast<Input*>(input);
    return in.guard.cancelled() ? -1 : SDL_SeekIO(in.file.get(), offset, whence);
}
Sint64 seek_bytes(void* input, Sint64 offset, int origin) {
    const auto whence = origin == SEEK_SET ? SDL_IO_SEEK_SET : origin == SEEK_CUR ? SDL_IO_SEEK_CUR : SDL_IO_SEEK_END;
    return seek_io(input, offset, whence);
}
template<class Bool, class Origin>
Bool dr_seek(void* file, int offset, Origin origin) {
    constexpr SDL_IOWhence origins[] = {SDL_IO_SEEK_SET, SDL_IO_SEEK_CUR, SDL_IO_SEEK_END};
    return seek_io(file, offset, origins[static_cast<int>(origin)]) >= 0;
}
template<class Bool, class Offset>
Bool dr_tell(void* file, Offset* offset) {
    *offset = tell_bytes(file);
    return *offset >= 0;
}
const OpusFileCallbacks opus_io = {
    [](void* f, unsigned char* dst, int n) { return static_cast<int>(read_bytes(f, dst, n)); },
    [](void* f, opus_int64 offset, int origin) { return seek_bytes(f, offset, origin) < 0 ? -1 : 0; },
    [](void* f) -> opus_int64 { return tell_bytes(f); },
    nullptr
};
const ov_callbacks vorbis_io = {
    [](void* dst, size_t unit, size_t count, void* f) { return unit ? read_bytes(f, dst, unit * count) / unit : 0; },
    [](void* f, ogg_int64_t offset, int origin) { return seek_bytes(f, offset, origin) < 0 ? -1 : 0; },
    nullptr,
    [](void* f) -> long {
        const auto pos = tell_bytes(f);
        return pos > std::numeric_limits<long>::max() ? -1 : static_cast<long>(pos);
    }
};

uint64_t at_rate(uint64_t frames, int from, int to) {
    if (from < 1 || to < 1 || frames > std::numeric_limits<uint64_t>::max() / to) return 0;
    return frames * to / from;
}

struct Audio {
    Input input;
    const Format format;
    drwav wav{};
    drflac* flac = nullptr;
    drmp3 mp3{};
    OggVorbis_File vorbis{};
    OggOpusFile* opus = nullptr;
    bool opened = false;
    int channels = 0, rate = 0;
    uint64_t length = 0;

    Audio(const std::filesystem::path& path, Format type, DecodeGuard guard = {})
        : input{open(path), std::move(guard)}, format(type) {
        if (!input.file) return;
        switch (format) {
        case Format::wav:
            opened = drwav_init(&wav, read_bytes, dr_seek<drwav_bool32>, dr_tell<drwav_bool32>, &input, nullptr);
            if (opened) channels = wav.channels, rate = wav.sampleRate, length = wav.totalPCMFrameCount;
            break;
        case Format::flac:
            flac = drflac_open(read_bytes, dr_seek<drflac_bool32>, dr_tell<drflac_bool32>, &input, nullptr);
            if (flac) opened = true, channels = flac->channels, rate = flac->sampleRate, length = flac->totalPCMFrameCount;
            break;
        case Format::mp3:
            opened = drmp3_init(&mp3, read_bytes, dr_seek<drmp3_bool32>, dr_tell<drmp3_bool32>, nullptr, &input, nullptr);
            if (opened) channels = mp3.channels, rate = mp3.sampleRate;
            break;
        case Format::vorbis:
            opened = ov_open_callbacks(&input, &vorbis, nullptr, 0, vorbis_io) == 0;
            if (opened) {
                const auto* info = ov_info(&vorbis, 0);
                if (!info) break;
                channels = info->channels, rate = info->rate;
                for (int i = 1; i < ov_streams(&vorbis); ++i) {
                    const auto* link = ov_info(&vorbis, i);
                    if (!link || link->rate != rate || link->channels != channels) channels = 0;
                }
                length = std::max<ogg_int64_t>(0, ov_pcm_total(&vorbis, -1));
            }
            break;
        case Format::opus:
            opus = op_open_callbacks(&input, &opus_io, nullptr, 0, nullptr);
            if (opus) {
                opened = true, channels = 2, rate = sample_rate;
                length = std::max<ogg_int64_t>(0, op_pcm_total(opus, -1));
            }
            break;
        case Format::unknown: break;
        }
    }

    ~Audio() {
        if (!opened) return;
        switch (format) {
        case Format::wav: drwav_uninit(&wav); break;
        case Format::flac: drflac_close(flac); break;
        case Format::mp3: drmp3_uninit(&mp3); break;
        case Format::vorbis: ov_clear(&vorbis); break;
        case Format::opus: op_free(opus); break;
        case Format::unknown: break;
        }
    }

    bool valid() const { return opened && channels >= 1 && channels <= 8 && rate >= 1000 && rate <= 384000; }

    bool seek(uint64_t frame) {
        if (!frame) return true;
        switch (format) {
        case Format::wav: return drwav_seek_to_pcm_frame(&wav, frame);
        case Format::flac: return drflac_seek_to_pcm_frame(flac, frame);
        case Format::mp3: return drmp3_seek_to_pcm_frame(&mp3, frame);
        case Format::vorbis: return ov_pcm_seek(&vorbis, frame) == 0;
        case Format::opus: return op_pcm_seek(opus, frame) == 0;
        case Format::unknown: return false;
        }
        return false;
    }

    size_t read(float* dst, int frames) {
        switch (format) {
        case Format::wav: return drwav_read_pcm_frames_f32(&wav, frames, dst);
        case Format::flac: return drflac_read_pcm_frames_f32(flac, frames, dst);
        case Format::mp3: return drmp3_read_pcm_frames_f32(&mp3, frames, dst);
        case Format::vorbis: {
            float** planar;
            int link;
            const long n = ov_read_float(&vorbis, &planar, frames, &link);
            if (n <= 0) return 0;
            // Vorbis ordena el centro y el LFE de forma distinta a SDL.
            constexpr int order[][8] = {{0}, {0, 1}, {0, 2, 1}, {0, 1, 2, 3}, {0, 2, 1, 3, 4},
                {0, 2, 1, 5, 3, 4}, {0, 2, 1, 6, 5, 3, 4}, {0, 2, 1, 7, 5, 6, 3, 4}};
            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < channels; ++ch) *dst++ = planar[order[channels - 1][ch]][i];
            return n;
        }
        case Format::opus: return std::max(0, op_read_float_stereo(opus, dst, frames * 2));
        case Format::unknown: return 0;
        }
        return 0;
    }
};

std::string label(const std::filesystem::path& path, const TagLib::Tag* tag) {
    if (tag && !tag->title().stripWhiteSpace().isEmpty() && !tag->artist().stripWhiteSpace().isEmpty())
        return tag->artist().stripWhiteSpace().to8Bit(true) + " - " + tag->title().stripWhiteSpace().to8Bit(true);
    std::string name = utf8(path.stem());
    const auto n = name.find_first_not_of("0123456789");
    if (n != 0 && n != std::string::npos) {
        const auto rest = name.find_first_not_of(" ._-", n);
        if (rest != std::string::npos) name.erase(0, rest);
    }
    return name;
}

uint64_t mp3_length(TagLib::MPEG::File& file) {
    const auto first = file.firstFrameOffset(), last = file.lastFrameOffset(), bytes = file.length();
    if (first < 0 || last <= first || last > bytes - 4) return 0;
    const TagLib::MPEG::Header head(&file, first, true);
    if (!head.isValid() || head.layer() != 3 || head.frameLength() <= 0 || head.sampleRate() <= 0) return 0;

    const auto* props = file.audioProperties();
    const auto* xing = props ? props->xingHeader() : nullptr;
    const auto tail = TagLib::MPEG::Header(&file, last, false);
    if (!tail.isValid() || tail.frameLength() > bytes - last || tail.sampleRate() != head.sampleRate()) return 0;
    if (xing && xing->isValid() && xing->totalFrames() > 0 &&
        xing->totalFrames() <= (last - first) / 4 + 1 &&
        (!xing->totalSize() || xing->totalSize() <= bytes - first + head.frameLength()))
        return at_rate(uint64_t(xing->totalFrames()) * head.samplesPerFrame(), head.sampleRate(), sample_rate);

    uint64_t samples = 0;
    for (auto at = first; at <= last;) {
        const TagLib::MPEG::Header frame(&file, at, false);
        if (!frame.isValid() || frame.layer() != 3 || frame.sampleRate() != head.sampleRate() ||
            frame.frameLength() <= 0 || frame.frameLength() > bytes - at) return 0;
        samples += frame.samplesPerFrame();
        at += frame.frameLength();
        if (at > last && at != last + tail.frameLength()) return 0;
    }
    return at_rate(samples, head.sampleRate(), sample_rate);
}

}  // namespace

std::string utf8(const std::filesystem::path& path) {
    const auto s = path.u8string();
    return {s.begin(), s.end()};
}

Format format_for(const std::filesystem::path& path) {
    std::string ext = utf8(path.extension());
    for (char& c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (ext == ".mp3") return Format::mp3;
    if (ext == ".wav") return Format::wav;
    if (ext == ".flac") return Format::flac;
    if (ext == ".opus") return Format::opus;
    if (ext == ".ogg" || ext == ".oga") return Format::vorbis;
    return Format::unknown;
}

TrackInfo inspect(const std::filesystem::path& path, Format format, bool& readable, std::stop_token stop) {
    TagLib::FileStream stream(path.c_str(), true);
    readable = stream.isOpen();
    if (!readable || stop.stop_requested()) return {};
    if (format == Format::mp3) {
        TagLib::MPEG::File file(&stream, true, TagLib::AudioProperties::Fast);
        const uint64_t frames = mp3_length(file);
        return frames ? TrackInfo{format, frames, label(path, file.tag())} : TrackInfo{};
    }

    auto audio = std::make_unique<Audio>(path, format, DecodeGuard{.stop = stop});
    if (!audio->valid() && format == Format::vorbis) {
        format = Format::opus;
        audio = std::make_unique<Audio>(path, format, DecodeGuard{.stop = stop});
    }
    if (!audio->valid() || !audio->length) return {};
    TagLib::FileRef tags(&stream, false);
    return {format, at_rate(audio->length, audio->rate, sample_rate), label(path, tags.isNull() ? nullptr : tags.tag())};
}

struct Decoder::Impl {
    Audio audio;
    Stream stream{nullptr, SDL_DestroyAudioStream};
    std::array<float, 1024 * 8> input;
    bool eof = false;

    Impl(const std::filesystem::path& path, Format format, uint64_t start, DecodeGuard guard)
        : audio(path, format, std::move(guard)) {
        if (!audio.valid() || !audio.seek(at_rate(start, sample_rate, audio.rate))) return;
        const SDL_AudioSpec src{SDL_AUDIO_F32, audio.channels, audio.rate}, dst{SDL_AUDIO_S16, 2, sample_rate};
        stream.reset(SDL_CreateAudioStream(&src, &dst));
    }
};

Decoder::Decoder(const std::filesystem::path& path, Format format, uint64_t start, DecodeGuard guard)
    : impl_(std::make_unique<Impl>(path, format, start, std::move(guard))) {}
Decoder::~Decoder() = default;

size_t Decoder::read(std::span<int16_t> output) {
    auto& d = *impl_;
    if (!d.stream) return 0;
    const int bytes = static_cast<int>(output.size_bytes());
    while (!d.eof && SDL_GetAudioStreamAvailable(d.stream.get()) < bytes) {
        const size_t n = d.audio.read(d.input.data(), 1024);
        if (!n) {
            d.eof = true;
            SDL_FlushAudioStream(d.stream.get());
        } else if (!SDL_PutAudioStreamData(d.stream.get(), d.input.data(), n * d.audio.channels * sizeof(float))) {
            d.eof = true;
        }
    }
    return std::max(0, SDL_GetAudioStreamData(d.stream.get(), output.data(), bytes)) / (2 * sizeof(int16_t));
}

}  // namespace host::radio
