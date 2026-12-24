// Guardar y Compartir reciben el mismo PNG local. JNI presta los píxeles
// durante la llamada; el hilo de escritura solo usa la copia.
#include "host.hpp"
#include "android/android.hpp"
#include "rt_host.hpp"

#include <png.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#endif

namespace host {
namespace {

namespace fs = std::filesystem;
using namespace rt::android;

struct Photo {
    int32_t width, height;
    std::vector<uint8_t> pixels;
};

std::mutex g_photo_mu;
std::thread g_writer;
rt::Ctx* g_photo_owner = nullptr;  // desde que llega JNI hasta GAME_PhotoDone
bool g_photo_share = false, g_photo_written = false;

fs::path path_from_utf8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string utf8(const fs::path& path) {
    const auto s = path.u8string();
    return {s.begin(), s.end()};
}

struct Temporary {
    fs::path dir, file;
    ~Temporary() {
        std::error_code ignored;
        fs::remove(file, ignored);
        fs::remove(dir, ignored);
    }
};

// Publica la captura completa sin sustituir otra del mismo segundo.
std::error_code publish(const fs::path& temporary, const fs::path& destination) {
#if defined(_WIN32)
    if (MoveFileW(temporary.c_str(), destination.c_str())) return {};
    const auto error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS)
        return std::make_error_code(std::errc::file_exists);
    return {static_cast<int>(error), std::system_category()};
#else
#if defined(__linux__) && defined(RENAME_NOREPLACE)
    if (renameat2(AT_FDCWD, temporary.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE) == 0) return {};
    const auto error = std::error_code(errno, std::generic_category());
    if (error != std::errc::function_not_supported && error != std::errc::operation_not_supported
        && error != std::errc::invalid_argument) return error;
#endif
    std::error_code error_link;
    fs::create_hard_link(temporary, destination, error_link);
    return error_link;
#endif
}

fs::path write_png(const fs::path& folder, const std::string& stamp, const Photo& photo) {
    fs::create_directories(folder);
    const auto prefix = ".payback3-" + std::to_string(SDL_GetPerformanceCounter()) + "-";
    fs::path temporary;
    for (unsigned i = 0;; ++i) {
        temporary = folder / (prefix + std::to_string(i));
        if (fs::create_directory(temporary)) break;
    }
    Temporary tmp{temporary, temporary / "foto.tmp"};
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = photo.width;
    image.height = photo.height;
    image.format = PNG_FORMAT_RGB;
#if defined(_WIN32)
    FILE* file = _wfopen(tmp.file.c_str(), L"wb");
#else
    FILE* file = std::fopen(tmp.file.c_str(), "wb");
#endif
    if (!file) throw fs::filesystem_error("abrir PNG", tmp.file, {errno, std::generic_category()});
    const bool encoded = png_image_write_to_stdio(&image, file, 0, photo.pixels.data(), 0, nullptr);
    const int close_error = std::fclose(file);
    if (!encoded) throw std::runtime_error(image.message);
    if (close_error) throw fs::filesystem_error("cerrar PNG", tmp.file, {errno, std::generic_category()});

    for (unsigned i = 0;; ++i) {
        const auto suffix = i ? "_" + std::to_string(i) : "";
        const auto destination = folder / (stamp + suffix + ".png");
        const auto error = publish(tmp.file, destination);
        if (!error) return destination;
        if (error != std::errc::file_exists) throw fs::filesystem_error("publicar PNG", destination, error);
    }
}

std::string photo_stamp() {
    SDL_DateTime dt;
#if defined(_WIN32)
    SYSTEMTIME local;
    GetLocalTime(&local);
    dt = {.year = local.wYear, .month = local.wMonth, .day = local.wDay,
          .hour = local.wHour, .minute = local.wMinute, .second = local.wSecond};
#else
    SDL_Time now;
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &dt, true))
        throw std::runtime_error(SDL_GetError());
#endif
    char name[64];
    std::snprintf(name, sizeof(name), "Payback3_%04d%02d%02d_%02d%02d%02d",
                  dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    return name;
}

fs::path save_photo(Photo& photo) {
    // Compacta la copia RGBA en el hilo de guardado, conservando los valores RGB.
    size_t rgb = 0;
    for (size_t rgba = 0; rgba < photo.pixels.size(); rgba += 4) {
        photo.pixels[rgb++] = photo.pixels[rgba];
        photo.pixels[rgb++] = photo.pixels[rgba + 1];
        photo.pixels[rgb++] = photo.pixels[rgba + 2];
    }
    photo.pixels.resize(rgb);
    const auto stamp = photo_stamp();
    const auto fallback = path_from_utf8(paths().internal_data) / "fotos";
#ifdef _WIN32
    // Se lee como UTF-16 para conservar rutas Unicode; el valor lo fija la prueba o el usuario.
    if (const DWORD n = GetEnvironmentVariableW(L"PB3_FOTO_DIR", nullptr, 0); n > 1) {
        std::wstring dir(n, L'\0');
        if (const DWORD got = GetEnvironmentVariableW(L"PB3_FOTO_DIR", dir.data(), n); got > 0 && got < n) {
            dir.resize(got);
            return write_png(fs::path(dir), stamp, photo);
        }
    }
#else
    // PB3_FOTO_DIR permite fijar la carpeta de capturas (pruebas o instalaciones sin Imágenes).
    if (const char* dir = std::getenv("PB3_FOTO_DIR"); dir && *dir)
        return write_png(path_from_utf8(dir), stamp, photo);
#endif
    if (const char* folder = SDL_GetUserFolder(SDL_FOLDER_PICTURES)) {
        try {
            const auto pictures = path_from_utf8(folder);
            if (fs::is_directory(pictures)) return write_png(pictures / "Payback 3", stamp, photo);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "[foto] error en la carpeta Imágenes: %s\n", e.what());
        }
    }
    std::fprintf(stderr, "[foto] Imágenes no disponible, usando %s\n", utf8(fallback).c_str());
    return write_png(fallback, stamp, photo);
}

void write_photo(Photo photo) {
    try {
        const auto saved = save_photo(photo);
        std::fprintf(stderr, "[foto] %d x %d PNG en %s\n", photo.width, photo.height, utf8(saved).c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[foto] error al guardar: %s\n", e.what());
    }
    std::lock_guard<std::mutex> lock(g_photo_mu);
    g_photo_written = true;
}

JavaResult queue_photo(const std::vector<JavaArg>& args, bool hdr, bool share) {
    std::lock_guard<std::mutex> lock(g_photo_mu);
    if (g_photo_owner) return {};
    if (g_writer.joinable()) g_writer.join();
    g_photo_owner = rt::thread_ctx();
    g_photo_share = share;
    g_photo_written = false;
    try {
        const size_t size_arg = hdr ? 2 : 1;
        const auto width = static_cast<int32_t>(args.at(size_arg).i);
        const auto height = static_cast<int32_t>(args.at(size_arg + 1).i);
        const JavaBuffer buffer = java_buffer(args.at(0).i);
        if (width <= 0 || height <= 0 || width > std::numeric_limits<int32_t>::max() / 4
            || !buffer.data || static_cast<uint64_t>(width) * height * 4 > buffer.size) {
            std::fprintf(stderr,
                         "[foto] diagnostico: args=%zu hdr=%d share=%d ref0=0x%llx ref1=0x%llx "
                         "w=%d h=%d data=%p size=%zu\n",
                         args.size(), (int)hdr, (int)share,
                         args.size() > 0 ? (unsigned long long)args[0].i : 0ull,
                         args.size() > 1 ? (unsigned long long)args[1].i : 0ull,
                         (int)width, (int)height, (const void*)buffer.data, buffer.size);
            throw std::runtime_error("búfer JNI de Foto inválido");
        }
        const size_t bytes = static_cast<size_t>(width) * height * 4;
        Photo photo{width, height, {buffer.data, buffer.data + bytes}};
        g_writer = std::thread(write_photo, std::move(photo));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[foto] error al recibir la captura: %s\n", e.what());
        g_photo_written = true;
    }
    return {};
}

}  // namespace

void photo_init() {
    for (const bool share : {false, true}) {
        const std::string method = share ? "ANDROID_SharePhoto" : "ANDROID_SavePhoto";
        set_java_method(method + " (Ljava/nio/ByteBuffer;II)V",
                        [share](const auto& args) { return queue_photo(args, false, share); });
        set_java_method(method + "HDR (Ljava/nio/ByteBuffer;Ljava/nio/ByteBuffer;IIF)V",
                        [share](const auto& args) { return queue_photo(args, true, share); });
    }
}

bool photo_writing_share() {
    std::lock_guard<std::mutex> lock(g_photo_mu);
    return g_photo_owner && g_photo_share;
}

void photo_complete(rt::Ctx* c) {
    bool share;
    {
        std::lock_guard<std::mutex> lock(g_photo_mu);
        if (g_photo_owner != c || !g_photo_written) return;
        share = g_photo_share;
        g_photo_owner = nullptr;
    }
    static const auto done = rt::export_addr("Java_net_apex_1designs_pb3_PaybackActivity_GAME_1PhotoDone");
    if (done) {
        const rt::Ctx saved = *c;
        rt::call(c, rt::g_base + done, activity().env, activity().object, share ? 1 : 0);
        *c = saved;
    }
}

void photo_wait() {
    std::thread writer;
    {
        std::lock_guard<std::mutex> lock(g_photo_mu);
        writer = std::move(g_writer);
    }
    if (writer.joinable()) writer.join();
}

}  // namespace host
