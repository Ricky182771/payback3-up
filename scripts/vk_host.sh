#!/usr/bin/env bash
# vk_host.sh SALIDA — versión, extensiones y capas de instancia Vulkan del PC (RADV), sacadas de
# vulkaninfo, en el formato que lee runtime/android/vulkan.cpp (PB3_VK_HOST):
#   version M.m.p / ext NOMBRE REV / layer NOMBRE 1
set -euo pipefail
vulkaninfo 2>/dev/null | awk '
  /^Vulkan Instance Version:/ { print "version " $4 }
  /^Instance Extensions:/ { s = "ext"; next }
  /^$/ { s = "" }
  s == "ext" && /extension revision/ { print "ext " $1 " " $NF }
  /^VK_LAYER_/ { print "layer " $1 " 1" }' > "$1"
