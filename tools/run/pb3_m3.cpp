// pb3_m3 — el juego recompilado desde la carga hasta vkCreateInstance (M3, tarea 4), en el PC.
//
//   pb3_m3 libpayback3.so libbionic.so ASSETS OUT [segundos]
//
// Rutas de datos (GameActivity.internalDataPath/externalDataPath/obbPath) por entorno:
//   PB3_DATA (por defecto ~/.local/share/payback3), PB3_EXT (…/payback3-ext), PB3_OBB (…/payback3-obb).
// PB3_VK_HOST: datos de Vulkan del PC (scripts/vk_host.sh). PB3_NOTRACE=1 desactiva la traza.
// En OUT: una traza por hilo lógico (T0.txt, T0.1.txt…), vkCreateInstance.txt, datos_internos.txt, tiempo.txt
// y, si el build es de recomp --count, counts.tsv (dirección, ejecuciones) de las funciones ejecutadas.
#include <elf.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "rt_count.hpp"
#include "android/android.hpp"
#include "elf_image.hpp"
#include "rt_host.hpp"
#include "trace.hpp"

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "uso: %s libpayback3.so libbionic.so ASSETS OUT [segundos]\n", argv[0]);
        return 1;
    }
#ifdef _WIN32
    std::string home = pb3_home_env();
#else
    std::string home = std::getenv("HOME") ? std::getenv("HOME") : ".";
#endif
    auto env = [&](const char* k, const std::string& d) { const char* v = std::getenv(k); return std::string(v ? v : d.c_str()); };
    rt::android::Paths p;
    p.internal_data = env("PB3_DATA", home + "/.local/share/payback3");
    p.external_data = env("PB3_EXT", home + "/.local/share/payback3-ext");
    p.obb = env("PB3_OBB", home + "/.local/share/payback3-obb");
    p.assets = argv[3];
    rt::android::set_paths(p);
    rt::android::reserve_low_fds();
    std::string out = argv[4];
    int timeout = argc > 5 ? std::atoi(argv[5]) : 120;
    setenv("TZ", "UTC", 1);   // localtime igual en las dos bandas

    if (!std::getenv("PB3_NOTRACE")) {
        rt::trace_start(out);
        rt::trace_path_alias(p.internal_data, "$DATA");
        rt::trace_path_alias(p.external_data, "$EXT");
        rt::trace_path_alias(p.obb, "$OBB");
        rt::trace_path_alias(p.assets, "$ASSETS");
        rt::g_trace_handle_name = rt::handle_name;
    }
    rt::load_bionic(argv[2]);
    rt::check_target(argv[1]);
    rt::load_image(argv[1]);
    rt::trace_image(rt::g_base, rt::image_span());
    rt::Ctx* c = rt::thread_ctx();
    rt::trace_set_thread("T0", c->stack_lo, c->stack_hi);

    // Constructores (DT_INIT_ARRAY, ya relocalizado) y JNI_OnLoad, como System.loadLibrary.
    elfimg::Image img(argv[1]);
    uint64_t arr = img.dyn(DT_INIT_ARRAY), n = img.dyn(DT_INIT_ARRAYSZ) / 8;
    rt::trace_note("carga: DT_INIT_ARRAY (" + std::to_string(n) + ")");
    for (uint64_t i = 0; i < n; i++) rt::call(c, rt::ld<uint64_t>(rt::g_base + arr + 8 * i));
    rt::trace_note("carga: JNI_OnLoad");
    uint64_t r = rt::call(c, rt::g_base + rt::export_addr("JNI_OnLoad"), rt::jni_vm(), 0);
    rt::trace_note("carga: JNI_OnLoad = " + std::to_string((uint32_t)r));
    // Build con recomp --count: funciones ejecutadas y cuántas veces (out/counts.tsv).
    rt::android::set_before_exit([](const std::string& o) { rt::write_counts((o + "/counts.tsv").c_str()); });
    return rt::android::run_lifecycle(out, timeout);
}
