// win_extras.h — cosas que se incluyen por todas partes en Windows (vía -include).
// Reexporta mmap/dlfcn y define st_atim/st_mtim/st_ctim como macros sobre st_atime...
// (No se usan aquí: los usos directos de struct stat se adaptan con #ifdef _WIN32.)
#pragma once
#include "win_prelude.hpp"
#include "sys/mman.h"
#include "dlfcn.h"
