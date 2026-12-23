template<class Proc> Proc gpu_proc(const char* name) {
    auto proc = instance_proc<Proc>(name);
    if (!proc) log(std::string("Vulkan: falta la función ") + name);
    return proc;
}

struct GpuProbe {
    PFN_vkGetPhysicalDeviceProperties properties = gpu_proc<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceFeatures features = gpu_proc<PFN_vkGetPhysicalDeviceFeatures>("vkGetPhysicalDeviceFeatures");
    PFN_vkEnumerateDeviceExtensionProperties extensions =
        gpu_proc<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties queues =
        gpu_proc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR presents =
        gpu_proc<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>("vkGetPhysicalDeviceSurfaceSupportKHR");
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR formats =
        gpu_proc<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>("vkGetPhysicalDeviceSurfaceFormatsKHR");

    const char* incompatibility(VkPhysicalDevice physical) const {
        VkPhysicalDeviceFeatures caps{};
        features(physical, &caps);
        if (tex_mode() == TEX_DRIVER && !caps.textureCompressionASTC_LDR) return "falta textureCompressionASTC_LDR";
        if (tex_mode() != TEX_DRIVER && !caps.textureCompressionBC) return "falta textureCompressionBC (BC7)";

        uint32_t count = 0;
        if (extensions(physical, nullptr, &count, nullptr) != VK_SUCCESS) return "falló vkEnumerateDeviceExtensionProperties";
        std::vector<VkExtensionProperties> available(count);
        if (extensions(physical, nullptr, &count, available.data()) != VK_SUCCESS) return "falló vkEnumerateDeviceExtensionProperties";
        available.resize(count);
        if (!has_ext(available, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) return VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        if (tex_mode() != TEX_DRIVER) {
            for (const char* name : kTextureExtensions)
                if (!has_ext(available, name)) return name;
        }

        queues(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        queues(physical, &count, families.data());
        constexpr auto required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        for (uint32_t i = 0; i < count; ++i) {
            if ((families[i].queueFlags & required) != required || !families[i].queueCount) continue;
            VkBool32 present = VK_FALSE;
            if (presents(physical, i, g_selection_surface, &present) != VK_SUCCESS) return "falló vkGetPhysicalDeviceSurfaceSupportKHR";
            if (!present) continue;
            uint32_t formats_count = 0;
            if (formats(physical, g_selection_surface, &formats_count, nullptr) != VK_SUCCESS) return "falló vkGetPhysicalDeviceSurfaceFormatsKHR";
            return formats_count ? nullptr : "la superficie no ofrece formatos";
        }
        return "falta una cola gráfica y de cómputo con presentación";
    }
};

std::string gpu_uuid(VkPhysicalDevice physical, PFN_vkGetPhysicalDeviceProperties2KHR properties2) {
    if (!properties2) return {};
    VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
    properties2(physical, &properties);
    std::string uuid;
    for (size_t i = 0; i < VK_UUID_SIZE; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) uuid += '-';
        uuid += fmt("%02x", static_cast<unsigned>(id.deviceUUID[i]));
    }
    return uuid;
}

struct GpuSelection {
    VkResult result;
    std::vector<VkPhysicalDevice> devices;
};
std::optional<GpuSelection> g_gpu_selection;

GpuSelection choose_gpu(VkInstance instance, PFN_vkEnumeratePhysicalDevices enumerate) {
    if (!enumerate || !g_selection_surface) {
        log(!enumerate ? "Vulkan: falta la función vkEnumeratePhysicalDevices" : "Vulkan: falta la superficie para elegir una GPU");
        return {VK_ERROR_INITIALIZATION_FAILED, {}};
    }
    const GpuProbe probe;
    if (!probe.properties || !probe.features || !probe.extensions || !probe.queues || !probe.presents || !probe.formats)
        return {VK_ERROR_INITIALIZATION_FAILED, {}};
    std::vector<VkPhysicalDevice> devices;
    VkResult result;
    uint32_t count;
    do {
        result = enumerate(instance, &count, nullptr);
        if (result != VK_SUCCESS) return {result, {}};
        devices.resize(count);
        if (count) result = enumerate(instance, &count, devices.data());
    } while (result == VK_INCOMPLETE);
    if (result != VK_SUCCESS) return {result, {}};
    devices.resize(count);

    const auto properties2 = g_query_device_uuid ? gpu_proc<PFN_vkGetPhysicalDeviceProperties2KHR>("vkGetPhysicalDeviceProperties2KHR") : nullptr;
    const auto& selector = g_plat->device_selector;
    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    int best_rank = 3;
    std::string best_name;
    for (auto device : devices) {
        VkPhysicalDeviceProperties p;
        probe.properties(device, &p);
        const auto uuid = gpu_uuid(device, properties2);
        const std::string label = std::string(p.deviceName) + (uuid.empty() ? "" : " [" + uuid + "]");
        const bool software = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        const bool matches = selector == "auto" ? !software : selector == "software" ? software : selector == p.deviceName || selector == uuid;
        if (!matches) {
            log("GPU omitida: " + label + (selector == "auto" ? " (software; requiere selección explícita)" : ""));
            continue;
        }
        if (const char* missing = probe.incompatibility(device)) {
            log("GPU incompatible: " + label + " (" + missing + ")");
            continue;
        }
        log("GPU compatible: " + label);
        const int rank = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 0 :
                         p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 1 : 2;
        if (rank >= best_rank) continue;
        best_rank = rank;
        chosen = device;
        best_name = label;
    }
    if (!chosen) {
        log("Vulkan: no hay una GPU compatible para gpu.dispositivo = " + selector);
        return {VK_ERROR_INCOMPATIBLE_DRIVER, {}};
    }
    log("Vulkan GPU: " + best_name);
    return {VK_SUCCESS, {chosen}};
}
