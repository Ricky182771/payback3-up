// vk_astc_test — ¿decodifica bien la emulación ASTC de RADV? (tarea 9a de M2)
//
// Sube un fichero .astc (formato de astcenc) a una imagen VK_FORMAT_ASTC_{BxB}_UNORM_BLOCK con
// vkCmdCopyBufferToImage, la copia a una imagen RGBA8 con vkCmdBlitImage (filtro NEAREST, mismo
// tamaño: el blit solo decodifica) y la lee a memoria. Escribe RGBA8 crudo para compararlo con
// la decodificación de astcenc en CPU (tools/astc/astc_compare.py).
//
// En la Radeon 610M hace falta vk_require_astc=true en el entorno.
// No usa shaders: el blit desde ASTC lo permite FORMAT_FEATURE_BLIT_SRC, que RADV anuncia.
//
// Uso: vk_astc_test entrada.astc salida.rgba
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#define VK(x)                                                                       \
    do {                                                                            \
        VkResult r_ = (x);                                                          \
        if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s -> %d\n", #x, r_); std::exit(1); } \
    } while (0)

namespace {

VkPhysicalDevice g_pd;
VkDevice g_dev;

uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    std::fprintf(stderr, "sin tipo de memoria adecuado\n");
    std::exit(1);
}

struct Buffer { VkBuffer b; VkDeviceMemory m; void* p; };
Buffer make_buffer(VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer B{};
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    VK(vkCreateBuffer(g_dev, &bi, nullptr, &B.b));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g_dev, B.b, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = mem_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkAllocateMemory(g_dev, &ai, nullptr, &B.m));
    VK(vkBindBufferMemory(g_dev, B.b, B.m, 0));
    VK(vkMapMemory(g_dev, B.m, 0, size, 0, &B.p));
    return B;
}

VkImage make_image(VkFormat fmt, uint32_t w, uint32_t h, VkImageUsageFlags usage) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent = {w, h, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    VkImage img;
    VK(vkCreateImage(g_dev, &ii, nullptr, &img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g_dev, img, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = mem_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory m;
    VK(vkAllocateMemory(g_dev, &ai, nullptr, &m));
    VK(vkBindImageMemory(g_dev, img, m, 0));
    return img;
}

void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = from;
    b.newLayout = to;
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}

VkFormat astc_format(int bx, int by) {
    if (bx == 4 && by == 4) return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
    if (bx == 6 && by == 6) return VK_FORMAT_ASTC_6x6_UNORM_BLOCK;
    if (bx == 8 && by == 8) return VK_FORMAT_ASTC_8x8_UNORM_BLOCK;
    std::fprintf(stderr, "bloque %dx%d no soportado por este test\n", bx, by);
    std::exit(1);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) { std::fprintf(stderr, "uso: %s entrada.astc salida.rgba\n", argv[0]); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), {});
    // Cabecera de astcenc: magic 13 AB A1 5C, bloque x/y/z (1 byte c/u), tamaño x/y/z (3 bytes c/u).
    if (file.size() < 16 || file[0] != 0x13 || file[1] != 0xAB || file[2] != 0xA1 || file[3] != 0x5C) {
        std::fprintf(stderr, "%s no es un .astc\n", argv[1]);
        return 1;
    }
    int bx = file[4], by = file[5];
    uint32_t w = file[7] | file[8] << 8 | file[9] << 16, h = file[10] | file[11] << 8 | file[12] << 16;
    size_t data_size = file.size() - 16;
    size_t want = (size_t)((w + bx - 1) / bx) * ((h + by - 1) / by) * 16;
    if (data_size != want) { std::fprintf(stderr, "tamaño de datos %zu, esperado %zu\n", data_size, want); return 1; }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance inst;
    VK(vkCreateInstance(&ici, nullptr, &inst));
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, nullptr);
    std::vector<VkPhysicalDevice> pds(n);
    vkEnumeratePhysicalDevices(inst, &n, pds.data());
    // La primera GPU con ASTC LDR (con vk_require_astc=true, la Radeon; llvmpipe no lo tiene).
    for (auto pd : pds) {
        VkPhysicalDeviceFeatures ft;
        vkGetPhysicalDeviceFeatures(pd, &ft);
        if (ft.textureCompressionASTC_LDR) { g_pd = pd; break; }
    }
    if (!g_pd) { std::fprintf(stderr, "ninguna GPU anuncia textureCompressionASTC_LDR (¿falta vk_require_astc=true?)\n"); return 3; }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g_pd, &props);

    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &qn, qf.data());
    uint32_t qfi = 0;
    while (qfi < qn && !(qf[qfi].queueFlags & VK_QUEUE_GRAPHICS_BIT)) qfi++;   // el blit necesita cola gráfica
    float prio = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = qfi;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkPhysicalDeviceFeatures en{};
    en.textureCompressionASTC_LDR = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.pEnabledFeatures = &en;
    VK(vkCreateDevice(g_pd, &dci, nullptr, &g_dev));
    VkQueue q;
    vkGetDeviceQueue(g_dev, qfi, 0, &q);

    Buffer up = make_buffer(data_size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(up.p, file.data() + 16, data_size);
    Buffer down = make_buffer((VkDeviceSize)w * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    VkImage src = make_image(astc_format(bx, by), w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    VkImage dst = make_image(VK_FORMAT_R8G8B8A8_UNORM, w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex = qfi;
    VkCommandPool pool;
    VK(vkCreateCommandPool(g_dev, &pci, nullptr, &pool));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    VkCommandBuffer cb;
    VK(vkAllocateCommandBuffers(g_dev, &cai, &cb));
    VkCommandBufferBeginInfo bbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb, &bbi));

    barrier(cb, src, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(cb, up.b, src, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    barrier(cb, src, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    barrier(cb, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit blit{};
    blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = blit.dstOffsets[1] = {(int32_t)w, (int32_t)h, 1};
    vkCmdBlitImage(cb, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
    barrier(cb, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    vkCmdCopyImageToBuffer(cb, dst, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, down.b, 1, &reg);
    VK(vkEndCommandBuffer(cb));

    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    VK(vkCreateFence(g_dev, &fci, nullptr, &fence));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    VK(vkQueueSubmit(q, 1, &si, fence));
    VK(vkWaitForFences(g_dev, 1, &fence, VK_TRUE, 10'000'000'000ull));

    std::ofstream(argv[2], std::ios::binary).write(static_cast<char*>(down.p), (std::streamsize)w * h * 4);
    std::printf("%s: ASTC %dx%d, %ux%u -> %s (GPU: %s)\n", argv[1], bx, by, w, h, argv[2], props.deviceName);
    vkDeviceWaitIdle(g_dev);
    return 0;   // shortcut: sin destruir objetos; el proceso termina aquí
}
