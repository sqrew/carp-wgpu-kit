#pragma once
#include <stdlib.h>
#include "wgpu_helpers.h"
#include "wgpu_render_helpers.h"

typedef struct {
    WGPUBindGroupEntry entries[24];
    int count;
} C_Builder;
