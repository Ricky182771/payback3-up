// gpu_bench.cpp — ruta GPU de las texturas (M6): ¿decodifica ASTC bit a bit como astcenc (regla de Mesa)?, ¿cuánto tarda y
// qué calidad da el codificador? Vulkan sin ventana.
//   gpu_bench DIR [compila]   todos los .amct ASTC de DIR (hasta 4 Mtexels de cada uno) y, antes, bloques aleatorios de los 14 tamaños (casos raros y erróneos)
#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <stdexcept>

#include "bc7conv.hpp"
#include "transcoder/basisu_transcoder.h"
#include "transcoder/basisu_transcoder_internal.h"

namespace fs = std::filesystem;
#define VK(x) do { if (VkResult r_ = (x); r_ != VK_SUCCESS) throw std::runtime_error(std::string(#x) + " = " + std::to_string(r_)); } while (0)

struct Push { uint32_t src, row; int32_t w, h, bw, bh; };
struct Buf { VkBuffer b; VkDeviceMemory m; uint8_t* p; };
struct Gpu {
    VkDevice dev; VkQueue queue; VkCommandBuffer cb; VkPhysicalDeviceMemoryProperties mp; VkDescriptorSetLayout dsl; VkPipelineLayout pl;
    VkPipeline dec, enc; VkDescriptorPool dp; VkDescriptorSet sd, se; VkQueryPool qp; float period; Buf src, lut, rgba, bc7, back;
    Buf buffer(VkDeviceSize n, VkMemoryPropertyFlags want) {
        Buf b{};
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = n, bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VK(vkCreateBuffer(dev, &bi, nullptr, &b.b));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, b.b, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, mr.size, 0};
        while (ai.memoryTypeIndex < mp.memoryTypeCount && (!(mr.memoryTypeBits >> ai.memoryTypeIndex & 1) || (mp.memoryTypes[ai.memoryTypeIndex].propertyFlags & want) != want)) ai.memoryTypeIndex++;
        VK(vkAllocateMemory(dev, &ai, nullptr, &b.m));
        VK(vkBindBufferMemory(dev, b.b, b.m, 0));
        if (want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) VK(vkMapMemory(dev, b.m, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&b.p)));
        return b;
    }
    VkPipeline pipeline(const uint32_t* spv, size_t n) {
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, n, spv};
        VkShaderModule m;
        VK(vkCreateShaderModule(dev, &mi, nullptr, &m));
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr};
        ci.layout = pl;
        VkPipeline p;
        VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
        return p;
    }
    VkDescriptorSet set(std::initializer_list<VkBuffer> bufs) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dp, 1, &dsl};
        VkDescriptorSet s;
        VK(vkAllocateDescriptorSets(dev, &ai, &s));
        uint32_t i = 0;
        for (VkBuffer b : bufs) {
            VkDescriptorBufferInfo bi{b, 0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s, i++, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi, nullptr};
            vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
        }
        return s;
    }
    explicit Gpu(uint32_t max_texels) {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ii.pApplicationInfo = &app;
        VkInstance inst;
        VK(vkCreateInstance(&ii, nullptr, &inst));
        uint32_t n = 1;
        VkPhysicalDevice pd;
        vkEnumeratePhysicalDevices(inst, &n, &pd);
        if (!n) throw std::runtime_error("no hay GPU");
        VkPhysicalDeviceProperties pr;
        vkGetPhysicalDeviceProperties(pd, &pr);
        std::printf("GPU: %s\n", pr.deviceName);
        period = pr.limits.timestampPeriod;
        vkGetPhysicalDeviceMemoryProperties(pd, &mp);
        float prio = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &prio};   // familia 0: gráficos y compute, la del juego
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi;
        VK(vkCreateDevice(pd, &di, nullptr, &dev));
        vkGetDeviceQueue(dev, 0, 0, &queue);
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
        VkCommandPool cp;
        VK(vkCreateCommandPool(dev, &ci, nullptr, &cp));
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, cp, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VK(vkAllocateCommandBuffers(dev, &ca, &cb));
        VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 3, 0};
        VK(vkCreateQueryPool(dev, &qc, nullptr, &qp));
        VkDescriptorSetLayoutBinding b[3];
        for (uint32_t i = 0; i < 3; i++) b[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, b};
        VK(vkCreateDescriptorSetLayout(dev, &li, nullptr, &dsl));
        VkPushConstantRange pr2{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
        VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &dsl, 1, &pr2};
        VK(vkCreatePipelineLayout(dev, &pi, nullptr, &pl));
        auto& g = bc7::gpu();
        // Con MESA_SHADER_CACHE_DISABLE=true, lo que tarda RADV en compilarlos la primera vez (bloquea la carga del juego).
        auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        const double t0 = now();
        dec = pipeline(g.decode, g.decode_bytes);
        const double t1 = now();
        enc = pipeline(g.encode, g.encode_bytes);
        std::printf("compilar: astc_decode %.0f ms, bc7_encode %.0f ms\n", t1 - t0, now() - t1);
        const auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        src = buffer(max_texels * 2, host), lut = buffer(g.lut.size() * 4, host);
        rgba = buffer(max_texels * 4, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT), bc7 = buffer(max_texels, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        back = buffer(max_texels * 5, host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        std::memcpy(lut.p, g.lut.data(), g.lut.size() * 4);
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 6};
        VkDescriptorPoolCreateInfo dc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 2, 1, &ps};
        VK(vkCreateDescriptorPool(dev, &dc, nullptr, &dp));
        sd = set({src.b, rgba.b, lut.b}), se = set({rgba.b, bc7.b, lut.b});
    }
    // Deja en back los RGBA8 (ancho redondeado a 4) y detrás los bloques BC7. Devuelve los ms de cada pase.
    void run(const bc7::Astc& a, double ms[2]) {
        std::memcpy(src.p, a.blocks, a.bytes());
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        VK(vkBeginCommandBuffer(cb, &bi));
        vkCmdResetQueryPool(cb, qp, 0, 3);
        Push p{0, (uint32_t)(a.row_bytes() / 16), a.w, a.h, a.bw, a.bh};
        uint32_t e[2] = {(uint32_t)a.w, (uint32_t)a.h};
        uint32_t w4 = (uint32_t)(a.w + 3) & ~3u, h4 = (uint32_t)(a.h + 3) & ~3u;
        auto barrier = [&](VkPipelineStageFlags to, VkAccessFlags acc) {
            VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, acc};
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, to, 0, 1, &mb, 0, nullptr, 0, nullptr);
        };
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, qp, 0);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, dec);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &sd, 0, nullptr);
        vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
        vkCmdDispatch(cb, (w4 + 7) / 8, (h4 + 7) / 8, 1);
        barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, qp, 1);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, enc);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &se, 0, nullptr);
        vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof e, e);
        vkCmdDispatch(cb, (w4 / 4 + 7) / 8, (h4 / 4 + 7) / 8, 1);
        barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, qp, 2);
        VkBufferCopy c1{0, 0, (VkDeviceSize)w4 * h4 * 4}, c2{0, (VkDeviceSize)w4 * h4 * 4, (VkDeviceSize)w4 * h4};
        vkCmdCopyBuffer(cb, rgba.b, back.b, 1, &c1);
        vkCmdCopyBuffer(cb, bc7.b, back.b, 1, &c2);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
        VK(vkEndCommandBuffer(cb));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1, si.pCommandBuffers = &cb;
        VK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
        VK(vkQueueWaitIdle(queue));
        uint64_t t[3];
        VK(vkGetQueryPoolResults(dev, qp, 0, 3, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
        ms[0] = (double)(t[1] - t[0]) * period / 1e6, ms[1] = (double)(t[2] - t[1]) * period / 1e6;
    }
};

double psnr(const bc7::Astc& a, const std::vector<uint8_t>& ref, const uint8_t* bc, int c0, int c1) {   // solo los bloques enteros
    uint64_t s = 0, n = 0;
    for (int y = 0; y + 4 <= a.h; y += 4)
        for (int x = 0; x + 4 <= a.w; x += 4) {
            basist::color_rgba px[16];
            basist::bc7u::unpack_bc7(bc + ((size_t)(y / 4) * ((a.w + 3) / 4) + x / 4) * 16, px);
            for (int i = 0; i < 16; i++)
                for (int c = c0; c < c1; c++) { int d = px[i][c] - ref[((size_t)(y + i / 4) * a.w + x + i % 4) * 4 + c]; s += (uint64_t)(d * d), n++; }
        }
    return s ? 10 * std::log10(255.0 * 255.0 * (double)n / (double)s) : 99;
}

int main(int argc, char** argv) try {
    if (argc < 2) return 2;
    std::vector<std::string> v;
    for (auto& e : fs::recursive_directory_iterator(argv[1])) if (e.path().extension() == ".amct" && bc7::read_amct(e.path(), false).bw) v.push_back(e.path());
    std::sort(v.begin(), v.end());
    bc7::amct_init(std::getenv("GAME_SO"));
    // Nunca más de 4 Mtexels por envío, el mayor mip que sube el juego por la GPU: por encima de ~2 s el kernel da la cola
    // por colgada y la reinicia.
    Gpu g(4u << 20);
    if (argc > 2) return 0;   // solo compilar
    int bad = 0;
    auto decode = [](const bc7::Astc& a) {
        std::vector<uint8_t> ref((size_t)a.w * a.h * 4);
        bc7::parallel_for((a.h + bc7::kStrip - 1) / bc7::kStrip, 8, [&](int k) { int y = k * bc7::kStrip; bc7::decode_rows(a, y, std::min(bc7::kStrip, a.h - y), &ref[(size_t)y * a.w * 4]); });
        return ref;
    };
    // Píxeles distintos de los de astcenc, con el relleno de los bordes.
    auto differ = [&](const bc7::Astc& a, const std::vector<uint8_t>& ref) {
        size_t n = 0;
        const int w4 = (a.w + 3) & ~3, h4 = (a.h + 3) & ~3;
        for (int y = 0; y < h4; y++)
            for (int x = 0; x < w4; x++)
                n += std::memcmp(g.back.p + ((size_t)y * w4 + x) * 4, &ref[((size_t)std::min(y, a.h - 1) * a.w + std::min(x, a.w - 1)) * 4], 4) != 0;
        return n;
    };
    std::mt19937 rng(6);
    const int k[14][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    double ms[2];
    for (auto& b : k) {
        std::vector<uint8_t> rnd(128 * 128 * 16);
        for (auto& x : rnd) x = (uint8_t)rng();
        for (size_t i = 0; i < rnd.size(); i += 16 * 64) { rnd[i] = 0xfc; rnd[i + 1] = (uint8_t)(rng() & 1 ? 0xfd : 0xff); if (rng() & 1) std::memset(&rnd[i + 2], 0xff, 6); }   // color constante
        bc7::Astc a{b[0], b[1], 128 * b[0] - 1, 128 * b[1] - 2, rnd.data()};
        auto ref = decode(a);
        g.run(a, ms);
        size_t n = differ(a, ref), err = 0;
        for (size_t i = 0; i < ref.size(); i += 4) err += ref[i] == 255 && ref[i + 1] == 0 && ref[i + 2] == 255;
        std::printf("aleatorios %2dx%-2d: %zu píxeles distintos de %zu (%.0f %% de color de error)\n", b[0], b[1], n, ref.size() / 4, 400.0 * (double)err / (double)ref.size());
        bad += n != 0;
    }
    double mt = 0, td = 0, te = 0, sum_g = 0, sum_c = 0, worst = 99;
    std::string worst_name;
    for (auto& f : v) {
        bc7::Amct m = bc7::read_amct(f, true);
        bc7::Astc a{m.bw, m.bh, m.w, std::min(m.h, (4 << 20) / m.w / bc7::kStrip * bc7::kStrip), m.data.data()};
        auto ref = decode(a);
        g.run(a, ms);
        size_t n = differ(a, ref);
        const uint8_t* bc = g.back.p + (size_t)((a.w + 3) & ~3) * ((a.h + 3) & ~3) * 4;
        std::vector<uint8_t> cpu(bc7::bc7_bytes(a.w, a.h));
        bc7::convert(a, bc7::encode_default, 8, cpu.data());
        double pg = psnr(a, ref, bc, 0, 3), pc = psnr(a, ref, cpu.data(), 0, 3), ag = psnr(a, ref, bc, 3, 4), ac = psnr(a, ref, cpu.data(), 3, 4);
        if (n || a.w * a.h > 900000) std::printf("%-36s %2dx%-2d %4dx%-4d %zu píxeles distintos; decodificar %.1f ms, codificar %.1f ms; PSNR RGB %.2f (CPU %.2f), A %.2f (CPU %.2f)\n", fs::path(f).stem().string().c_str(), a.bw, a.bh, a.w, a.h, n, ms[0], ms[1], pg, pc, ag, ac);
        bad += n != 0, mt += a.w * a.h / 1e6, td += ms[0], te += ms[1], sum_g += pg, sum_c += pc;
        if (pg < worst) worst = pg, worst_name = fs::path(f).stem();
    }
    std::printf("%zu texturas, %.1f Mtexels: %d con diferencias al decodificar. GPU: decodificar %.0f ms (%.0f Mtexels/s), codificar %.0f ms (%.0f Mtexels/s). PSNR RGB medio %.2f (CPU %.2f), peor %.2f (%s)\n",
                v.size(), mt, bad, td, mt / td * 1000, te, mt / te * 1000, sum_g / (double)v.size(), sum_c / (double)v.size(), worst, worst_name.c_str());
    return bad ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "gpu_bench: %s\n", e.what());
    return 1;
}
