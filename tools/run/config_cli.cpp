// Puente de configuración para el motor. UTF-8 por stdin/stdout, sin arrancar el juego.
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include <iostream>
#include <iterator>
#include <stdexcept>

#include "host.hpp"

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    try {
        const std::string_view command = argc == 2 ? argv[1] : "";
        if (command == "defectos") std::cout << host::config_defaults();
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
