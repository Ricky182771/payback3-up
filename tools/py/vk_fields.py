#!/usr/bin/env python3
"""vk_fields.py — genera runtime/android/vk_fields.inc desde vulkan_core.h (cabecera de Khronos,
no del juego): los campos de VkPhysicalDeviceLimits y VkPhysicalDeviceFeatures, para registrar
las consultas del juego con nombre (M4, tarea 2).   uso: vk_fields.py [vulkan_core.h] > vk_fields.inc"""
import re, sys
h = open(sys.argv[1] if len(sys.argv) > 1 else '/usr/include/vulkan/vulkan_core.h').read()
def fields(name):
    m = re.search(r'typedef struct ' + name + r' \{(.*?)\} ' + name + ';', h, re.S)
    for line in m.group(1).strip().split('\n'):
        mm = re.match(r'(\w+)\s+(\w+)(?:\[(\d+)\])?$', line.strip().rstrip(';'))
        yield mm.group(1), mm.group(2), int(mm.group(3) or 1)
print('// Generado por tools/py/vk_fields.py desde vulkan_core.h. No editar a mano.')
print('#define VK_LIMITS(L) \\')
print(' \\\n'.join(f'  L({t}, {n}, {k})' for t, n, k in fields('VkPhysicalDeviceLimits')))
print('#define VK_FEATURES(F) \\')
print(' \\\n'.join(f'  F({n})' for _, n, _ in fields('VkPhysicalDeviceFeatures')))
