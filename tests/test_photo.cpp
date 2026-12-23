// Prueba de guardado sin cargar el juego. Envía un búfer RGBA por el mismo JNI que usa Foto.
#include "android/android.hpp"
#include "host.hpp"
#include "rt_host.hpp"

#include <png.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
namespace fs = std::filesystem;

constexpr std::string_view kJniSlots[] = {
#define VM(name)
#define ENV(name) name,
#include "jni_names.inc"
#undef ENV
#undef VM
};

struct TempDir {
    fs::path path;
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::string nepal_stamp(std::time_t seconds) {
    seconds += 5 * 3600 + 45 * 60;
    std::tm local{};
    gmtime_r(&seconds, &local);
    char name[64];
    std::strftime(name, sizeof(name), "Payback3_%Y%m%d_%H%M%S.png", &local);
    return name;
}

void test_photo(const fs::path& folder) {
    expect(setenv("TZ", "Asia/Kathmandu", 1) == 0 && setenv("HOME", folder.c_str(), 1) == 0 &&
           setenv("XDG_CONFIG_HOME", folder.c_str(), 1) == 0, "entorno de prueba");
    const auto pictures = folder / "Imágenes de prueba";
    fs::create_directory(pictures);
    std::ofstream(folder / "user-dirs.dirs") << "XDG_PICTURES_DIR=\"$HOME/Imágenes de prueba\"\n";

    rt::set_guest_localtime_utc();
    auto* c = rt::thread_ctx();
    const auto before = std::time(nullptr);
    c->x[0] = reinterpret_cast<uint64_t>(&before);
    rt::find_shim("localtime")(c);
    const auto* guest = reinterpret_cast<const std::tm*>(c->x[0]);
    expect(guest && guest->tm_gmtoff == 0 && guest->tm_zone && std::string_view(guest->tm_zone) == "UTC", "zona del juego");
    auto guest_time = *guest;
    expect(timegm(&guest_time) == before, "hora UTC del juego");

    host::photo_init();
    const uint64_t env = rt::android::jni_env();
    const auto* table = *reinterpret_cast<const uint64_t* const*>(env);
    auto jni = [&](std::string_view name, auto... args) {
        const auto slot = std::ranges::find(kJniSlots, name);
        expect(slot != std::end(kJniSlots), "función de JNI");
        return rt::call(c, table[slot - kJniSlots], env, args...);
    };
    const auto cls = jni("FindClass", "android/app/Activity");
    const auto object = rt::android::java_object("android/app/Activity");
    const auto method = jni("GetMethodID", cls, "ANDROID_SavePhoto", "(Ljava/nio/ByteBuffer;II)V");
    std::array<uint8_t, 16> rgba{255, 8, 0, 0, 0, 160, 9, 91, 4, 0, 255, 255, 200, 123, 63, 17};
    const auto buffer = jni("NewDirectByteBuffer", rgba.data(), rgba.size());
    const uint64_t args[]{buffer, 2, 2};
    jni("CallVoidMethodA", object, method, args);
    jni("DeleteLocalRef", buffer);
    rgba.fill(0);
    host::photo_wait();
    const auto after = std::time(nullptr);

    const auto output = pictures / "Payback 3";
    auto entries = fs::directory_iterator(output);
    expect(entries != fs::directory_iterator{}, "captura guardada");
    const auto png = entries->path();
    expect(++entries == fs::directory_iterator{}, "única captura y sin temporales");
    expect(png.filename() >= nepal_stamp(before) && png.filename() <= nepal_stamp(after), "nombre con hora de Nepal");

    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    expect(png_image_begin_read_from_file(&image, png.c_str()), "abrir PNG");
    const bool rgb = image.format == PNG_FORMAT_RGB && image.width == 2 && image.height == 2;
    image.format = PNG_FORMAT_RGB;
    std::array<uint8_t, 12> pixels{};
    const bool decoded = rgb && png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr);
    png_image_free(&image);
    expect(decoded && pixels == std::array<uint8_t, 12>{255, 8, 0, 0, 160, 9, 4, 0, 255, 200, 123, 63},
           "PNG RGB con los colores del búfer original");
}
}

int main() {
    try {
        auto path = (fs::temp_directory_path() / "pb3-foto-XXXXXX").string();
        expect(mkdtemp(path.data()) != nullptr, "crear directorio temporal");
        const TempDir temp{path};
        test_photo(temp.path);
        std::puts("foto: hora local, hora del juego UTC y PNG RGB correctos");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "foto: %s\n", e.what());
        return 1;
    }
}
