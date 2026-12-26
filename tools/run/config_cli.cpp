// Puente de configuración para el motor. UTF-8 por stdin/stdout, sin arrancar el juego.
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include <iostream>
#include <iterator>
#include <stdexcept>

#include <vulkan/vulkan_core.h>

#include "host.hpp"

namespace {
void list_gpus() {
#ifdef _WIN32
    const auto loader = "vulkan-1.dll";
#else
    const auto loader = "libvulkan.so.1";
#endif
    auto* library = SDL_LoadObject(loader);
    if (!library) return;
    const auto list = [library] {
        const auto proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_LoadFunction(library, "vkGetInstanceProcAddr"));
        if (!proc) return;
        const auto create = reinterpret_cast<PFN_vkCreateInstance>(proc(nullptr, "vkCreateInstance"));
        const VkInstanceCreateInfo info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        VkInstance instance{};
        if (!create || create(&info, nullptr, &instance) != VK_SUCCESS) return;
        const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(proc(instance, "vkDestroyInstance"));
        const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(proc(instance, "vkEnumeratePhysicalDevices"));
        const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(proc(instance, "vkGetPhysicalDeviceProperties"));
        uint32_t count = 0;
        if (enumerate && properties && enumerate(instance, &count, nullptr) == VK_SUCCESS && count) {
            std::vector<VkPhysicalDevice> devices(count);
            if (enumerate(instance, &count, devices.data()) >= VK_SUCCESS) {
                for (uint32_t i = 0; i < count; ++i) {
                    VkPhysicalDeviceProperties gpu{};
                    properties(devices[i], &gpu);
                    std::cout << gpu.deviceName << '\0';
                }
            }
        }
        destroy(instance, nullptr);
    };
    list();
    SDL_UnloadObject(library);
}
}

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    try {
        const std::string_view command = argc == 2 ? argv[1] : "";
        if (command == "defectos") std::cout << host::config_defaults();
        else if (command == "gpu") list_gpus();
        else {
            const std::string input{std::istreambuf_iterator<char>(std::cin), {}};
            if (command == "leer") std::cout << host::config_model(input);
            else if (command == "editar") {
                const auto split = input.find('\0');
                if (split == input.npos) throw std::runtime_error("faltan los cambios de configuración");
                std::cout << host::config_edit(input.substr(0, split), input.substr(split + 1));
            } else throw std::runtime_error("operación de configuración desconocida");
        }
        return std::cout ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 2;
    }
}
