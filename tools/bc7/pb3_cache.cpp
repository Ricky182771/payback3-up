// pb3_cache.cpp — caché de texturas BC7 fuera del juego (M6, tarea 3).
//   pb3_cache --preparar libpayback3.so ASSETS [--hilos N] [--cache DIR]   convierte el mip 0 de todos los .amct; si se corta,
//                                                                          la siguiente vez sigue por donde iba
//   pb3_cache --comprobar [--borrar] [--cache DIR]                         comprueba todas las entradas
// DIR por defecto: ~/.cache/payback3/bc7, la que usa el juego.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "bc7cache.hpp"

namespace fs = std::filesystem;

static int mem_available_mb() {
#ifdef _WIN32
    return 4096;   // sin /proc/meminfo; valor prudente para limitar los hilos
#else
    std::ifstream f("/proc/meminfo");
    for (std::string s; std::getline(f, s);) if (s.rfind("MemAvailable:", 0) == 0) return std::atoi(s.c_str() + 13) / 1024;
    return 0;
#endif
}
static int usage() {
    std::fprintf(stderr, "uso: pb3_cache --preparar libpayback3.so ASSETS [--hilos N] [--cache DIR]\n     pb3_cache --comprobar [--borrar] [--cache DIR]\n");
    return 2;
}

int main(int argc, char** argv) try {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);   // el lanzador lee el progreso por una tubería
#ifdef _WIN32
    std::string mode, so, assets, dir = std::string(pb3_home_env()) + "/.cache/payback3/bc7";
#else
    std::string mode, so, assets, dir = std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") + "/.cache/payback3/bc7";
#endif
    int threads = (int)std::max(1u, std::thread::hardware_concurrency());
    bool fix = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--preparar" && i + 2 < argc) mode = a, so = argv[i + 1], assets = argv[i + 2], i += 2;
        else if (a == "--comprobar") mode = a;
        else if (a == "--borrar") fix = true;
        else if (a == "--cache" && i + 1 < argc) dir = argv[++i];
        else if (a == "--hilos" && i + 1 < argc) threads = std::atoi(argv[++i]);
        else return usage();
    }
    if (mode.empty() || threads < 1) return usage();
    bc7::Cache cache(dir);
    if (mode == "--comprobar") {
        int total;
        uint64_t bytes;
        int bad = cache.check(fix, &total, &bytes);
        std::printf("%s: %d entradas, %.1f MB, %d dañadas%s\n", cache.dir().c_str(), total, bytes / 1e6, bad, bad && fix ? " (borradas)" : "");
        return bad ? 1 : 0;
    }
    struct Job { std::string path; int texels; };
    std::vector<Job> jobs;
    int biggest = 0;
    for (auto& e : fs::recursive_directory_iterator(assets))
        if (e.path().extension() == ".amct")
            if (bc7::Amct a = bc7::read_amct(e.path().string(), false); a.bw) jobs.push_back({e.path().string(), a.w * a.h}), biggest = std::max(biggest, a.w * a.h);
    if (jobs.empty()) throw std::runtime_error("no hay texturas ASTC (.amct) en " + assets);
    std::sort(jobs.begin(), jobs.end(), [](auto& x, auto& y) { return x.texels > y.texels; });
    // Cada hilo lleva una textura entera: el .amct, los bloques ASTC y los BC7 (8 bpp cada uno) y 2 MB de RGBA.
    const int per = biggest / 1000000 * 3 + 8, avail = mem_available_mb();
    if (int fit = std::max(1, avail / 2 / per); threads > fit) {
        std::printf("%d MB libres: %d hilos en lugar de %d\n", avail, fit, threads);
        threads = fit;
    }
    bc7::amct_init(so.c_str());
    double all = 0, done = 0;
    for (auto& j : jobs) all += j.texels;
    auto t0 = std::chrono::steady_clock::now();
    std::mutex mu;
    int n = 0, failed = 0;
    bc7::parallel_for((int)jobs.size(), threads, [&](int i) {
        std::string err;
        try {
            bc7::Amct a = bc7::read_amct(jobs[i].path, true);
            std::vector<uint8_t> out(bc7::bc7_bytes(a.w, a.h));
            if (!cache.get({a.bw, a.bh, a.w, a.h, a.data.data()}, 1, out.data())) err = "ASTC no válido";
        } catch (const std::exception& e) { err = e.what(); }
        std::lock_guard<std::mutex> l(mu);
        done += jobs[i].texels;
        if (!err.empty()) failed++, std::printf("ERROR %s: %s\n", jobs[i].path.c_str(), err.c_str());
        std::printf("[%3d/%zu] %3.0f %%  %s\n", ++n, jobs.size(), 100 * done / all, fs::path(jobs[i].path).stem().string().c_str());
        std::fflush(stdout);
    });
    std::printf("%.1f s con %d hilos. %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), threads, cache.report().c_str());
    return failed || cache.stats.write_errors ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "pb3_cache: %s\n", e.what());
    return 1;
}
