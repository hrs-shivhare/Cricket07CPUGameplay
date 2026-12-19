#ifndef CRICKET07_CPU_GAMEPLAY_PATCH_H
#define CRICKET07_CPU_GAMEPLAY_PATCH_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "logic.h"

typedef void (*CPU_Log)(const char *line);

BOOL CPU_Install(BYTE *image_base, const CPU_Config *config, CPU_Log log);

#endif
