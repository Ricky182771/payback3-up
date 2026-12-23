#pragma once

#include <cstdint>
#include <span>

namespace host::radio {

using Fill = void (*)(std::span<int16_t>) noexcept;

// nullptr devuelve la radio al juego. Fill recibe PCM estéreo a 48 kHz en el hilo del mezclador.
void replace_guest_radio(Fill fill);
bool vehicle_radio_active();

}  // namespace host::radio
